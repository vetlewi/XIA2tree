### XIA2tree architecture and data flow

This document explains how data flows through `XIA2tree`, from raw XIA list-mode files on disk to ROOT histograms and TTrees, and how the main components fit together.

---

### High-level overview

At a high level, `XIA2tree`:

- Reads raw XIA list-mode data files (32-bit words from XIA digitizers).
- Converts raw data into calibrated detector hits using a YAML configuration/calibration file.
- Groups hits into time-ordered clusters and then into events, based on coincidence windows and split times.
- Performs physics analysis (particle identification, excitation energy, gamma–particle coincidences, etc.).
- Fills ROOT histograms and, optionally, a ROOT TTree with selected events.
- Optionally calls user-defined sorting plugins for additional analysis.

The work is split into several *tasks* connected by lock-free queues and executed concurrently in a thread pool.

---

### Main components

- **Executable**
  - `XIA2tree` (`main.cpp`): parses command line options, loads configuration, constructs the pipeline, runs all tasks in parallel, and writes the ROOT output file.

- **Configuration and calibration**
  - `OCL::ConfigManager`: owns the detector mapping (crate/slot/channel → detector type + ID) and calibration coefficients.
  - `OCL::UserConfiguration`: owns analysis parameters, trigger type and sort mode, gates and excitation-curve parameters.
  - `ParticleRange`: provides a mapping between energy and range, used to compute particle thickness.

- **Data model**
  - `XIA_base_t`: low-level representation of a raw XIA event word.
  - `Entry_t`: calibrated detector hit (detector type, ID, calibrated energy, corrected time, etc.).
  - `Triggered_event`: a collection of `Entry_t` belonging to one event, plus information about which hit acted as the trigger (if any).

- **Pipeline tasks**
  - `Task::XIAReader`: reads raw XIA data from disk and produces a stream of `XIA_base_t` pointers.
  - `Task::Calibrator`: converts each raw word into a calibrated `Entry_t` using `OCL::ConfigManager`.
  - `Task::Buffer`: time-orders hits within a small window set by the `time_shift` spread, dropping (and counting) hits that arrive too late.
  - `Task::Singles`: fills the singles energy spectra and the charge integrator spectrum from every entry once, and passes the entries on unchanged.
  - `Task::Splitter`: splits blocks into smaller time-contiguous clusters based on a split-time gap.
  - `Task::Triggers`: constructs events around trigger hits, using coincidence windows and sort type.
  - `Task::MTSort` / `Sorters`: performs analysis on triggered events, fills histograms and optional TTrees, and delegates to user plugins.

- **ROOT output** (written with NoROOTo, without ROOT)
  - `ThreadSafeHistograms` / `OCL::Histogram` (external library): thread-safe histogram container; its `RootWriter` writes the histograms to the ROOT file.
  - `TTreeManager`: writes triggered events to the TTree `ocl_events`, with [NoROOTo](https://github.com/vetlewi/NoROOTo) (no ROOT needed).
  - `MetadataWriter`: writes counts and system information to the `Metadata` directory, also with NoROOTo.
  - `RootWriter` / `TFileMerger`: write histograms and merge multiple ROOT files into a single output file.

---

### Data flow: from disk to ROOT

The following sections describe the flow in order, referencing the main tasks and files.

#### 1. CLI parsing and setup

1. The `XIA2tree` executable parses the command line using the `CommandLineInterface` module.
2. It validates required parameters:
   - `-i` / `--input`: one or more raw list-mode files.
   - `-o` / `--output`: output ROOT filename (base name).
   - `-C` / `--CalibrationFile`: YAML configuration/calibration file.
3. It then:
   - Loads `OCL::ConfigManager` from the YAML file.
   - Constructs a `ParticleRange` from `-R` / `--RangeFile` if provided.
   - Loads `OCL::UserConfiguration` with analysis parameters (trigger type, sort type, gates, etc.).
   - Derives the histogram and (optional) tree output file names based on `-o` and the `-t` flag.

#### 2. Task graph and queues

The processing pipeline is built from tasks connected by lock-free queues:

```text
XIAReader  ->  Calibrator  ->  Buffer  ->  Singles  ->  Splitter  ->  Triggers  ->  MTSort (xN)
```

- Each arrow represents a concurrent queue.
- The first hops carry one item per raw entry (`XIAQueue_t`, `EntryQueue_t`). They are `BatchedQueue`s: the producer
  hands over 1024 items at a time, so the per-item cost of the hand-off (atomics, cache traffic, wake-ups) is paid once per
  batch. Items reach the consumer when a batch is full or the queue is finished. The later hops carry whole events and
  use `SPSCBlockingQueue` directly.
- All tasks run in parallel in a `ThreadPool`, so reading, calibration, event building and histogram filling can overlap.

#### 3. XIAReader: reading raw data

- **Input**: list of files passed via `-i`.
- **Output**: queue of `const XIA_base_t*`.

For each file:

- The data file is memory-mapped into virtual memory.
- `XIAReader` scans the mapped region and, for each XIA event word/header, enqueues a pointer to it in its output queue.
- The task can run with or without progress UI, but its logical output is the same: a stream of raw XIA words.

#### 4. Calibrator: raw → calibrated hits

- **Input**: queue of `const XIA_base_t*` from `XIAReader`.
- **Output**: queue of `Entry_t`.

For each raw XIA word:

1. `ConfigManager::keep(raw)` is called to decide whether this word corresponds to a detector type that should be kept.
2. If kept, `ConfigManager::operator()(raw)`:
   - Looks up the crate/slot/channel in its detector table.
   - Determines detector type and index.
   - Applies energy calibration (`quad`, `gain`, `shift`) and time offsets (`time_shift` / CFD shift).
   - Produces a calibrated `Entry_t` containing:
     - Detector type and ID.
     - Calibrated energy and timestamp.
     - CFD information and any additional metadata (e.g. QDC).
3. The resulting `Entry_t` is enqueued for the next stage.

#### 5. Buffer: time-ordering hits

- **Input**: queue of `Entry_t`.
- **Output**: queue of time-ordered `Entry_t`.

The raw XIA data stream is already time-ordered. Only the per-channel time calibration (`time_shift`) moves entries relative to each other, by at most the spread of the shifts. The buffer stage:

- Keeps entries in a small heap, ordered by calibrated time (timestamp plus CFD correction, in ps).
- Releases an entry once it is more than a fixed window older than the newest entry seen. The window is the `time_shift` spread from the configuration plus a 100 ns margin, so any entry that can still arrive comes after it.
- Drops an entry that arrives older than the last released entry, since it can no longer be put in order. Dropped entries are counted per channel and written to the output file's `Metadata` directory: the total as `LateEntriesDropped`, and per crate, module, channel, detector type and detector ID in the `LateEntriesDroppedPerChannel` tree.

#### 6. Singles: singles spectra

- **Input**: queue of time-ordered `Entry_t` from `Buffer`.
- **Output**: the same entries, unchanged and in the same order.

Singles sees every entry exactly once, before grouping and triggering. For LaBr, ΔE, E, PPAC and OSCAR front and back it fills
the raw (`energy_<det>`) and calibrated (`energy_cal_<det>`) energy spectra against detector ID, and it counts the charge
integrator (`qint`) entries per second of timestamp in `chargeIntegrator`. These are true singles: every entry is counted once,
whether or not it ends up in a triggered event.

Entries where the CFD failed go into separate spectra, `energy_<det>_cfdfail` and `energy_cal_<det>_cfdfail`, and are not in
`energy_<det>` and `energy_cal_<det>`. Add the two to get the spectrum of all entries.

The spectra are written to the directory `singles/<det>` of the output file, and `chargeIntegrator` to `singles`.

Entry filters (pileup, CFD failures, bad channels) belong in this stage, after the spectra are filled and before the entry is
passed on, so the Splitter groups only the entries that are kept and no extra queue hop is needed.

#### 7. Splitter: time-gap clustering

- **Input**: queue of time-ordered `Entry_t` from `Singles`.
- **Output**: queue of `std::vector<Entry_t>`.

On the incoming stream:

- The splitter scans neighboring hits and computes time differences.
- Whenever the gap between hits exceeds the configured split time (`-S`):
  - A new cluster is started.
- Each cluster is emitted as its own `std::vector<Entry_t>` into the next queue.

These clusters are small, time-contiguous groups of hits that are convenient for event building.

#### 8. Triggers: building events

- **Input**: queue of `std::vector<Entry_t>` from `Splitter`.
- **Output**: queue of `std::pair<std::vector<Entry_t>, int>` (the event and trigger index).

The trigger stage is controlled by:

- `-T` / `--Trigger`: detector type that defines triggers (e.g. `deDet`, `eDet`, `labr`).
- `-c` / `--coincidenceTime`: width of the coincidence window around each trigger.
- `-s` / `--sortType`: event definition mode (`coincidence`, `time`, `gap`).

For each incoming cluster, the trigger logic does one of:

- **`sortType = coincidence`**:
  - Find all hits of the trigger detector type.
  - For each trigger candidate, construct an event consisting of all hits whose times are within the coincidence window around that trigger.
  - Emit one `Triggered_event` per trigger candidate.

- **`sortType = time`**:
  - As for `coincidence`, but only hits from detector ID `0` of the trigger type are accepted as triggers.
  - Useful for time-alignment runs where a single detector serves as the reference.

- **`sortType = gap`**:
  - Events are defined by time gaps only.
  - If a trigger type is specified, clusters without any hit of that type may be discarded.
  - The event is essentially the whole cluster, with no distinguished trigger index.

Each event is represented as:

- A vector of `Entry_t` hits.
- An integer index pointing to the trigger hit inside that vector (or `-1` when there is no single trigger).

#### 9. MTSort and HistManager: analysis and histograms

- **Input**: queue of `Triggered_event` objects from the trigger stage.
- **Output**: filled histograms and, optionally, a TTree.

`Sorters` and `MTSort` provide the analysis layer:

- `Sorters` owns:
  - A shared `ThreadSafeHistograms` instance used across analysis threads.
  - One or more `MTSort` workers, each running in its own thread.
- Each `MTSort`:
  - Pulls events from the shared event queue.
  - Uses `HistManager` to:
    - Fill:
      - Per-detector histograms (time relative to the trigger, multiplicity). The energy spectra are singles, filled by `Task::Singles`. Written to `coincidence/<det>` in the output file.
      - ΔE–E plots and particle identification histograms.
      - Excitation-energy vs gamma-energy matrices.
      - Gated prompt/background spectra.
      - Other analysis histograms.
    - Compute quantities such as:
      - Particle thickness via `ParticleRange`.
      - Excitation energy via the analysis parameters.
  - Delegates to the `UserSortManager` to allow user-defined plugins to inspect and analyze each event.

At the end:

- `HistManager::Flush()` is called to flush any buffered histograms.
- `UserSortManager::Flush()` is called to allow plugins to finish and write their results.

##### Where the tree is written

With `-t`, a tree writer (`Tasks/TreeWriter.h`), in its own thread, is put in one of two places:

```text
-t all        Trigger  ->  EventTreeWriter  ->  Coincidence  ->  ParticleAnalysis
-t filtered   Trigger  ->  Coincidence  ->  ParticleAnalysis  ->  FilteredTreeWriter
-t none       Trigger  ->  Coincidence  ->  ParticleAnalysis
```

`Coincidence` and `ParticleAnalysis` fill their histograms and also work as filters: only events that pass go on. `Coincidence`
drops events whose trigger failed the CFD; `ParticleAnalysis` keeps only useful particle–gamma events (see `-t` in `docs/usage.md`).
`EventTreeWriter` writes every event and passes it on unchanged.

#### 10. ROOT output

Once all tasks are finished:

1. The output file (`-o`) is created with NoROOTo before the sort starts. With `-t`, a tree writer fills the tree `ocl_events` in it as events arrive.
2. After the sort, `MetadataWriter` adds the `Metadata` directory, and `RootWriter` (from the Histogram package) the histograms, as TH1D, TH2D and TH3D.
3. The file is closed, which writes the tree. ROOT is not used.

The final output is a single ROOT file containing:

- All histograms filled during the run.
- A TTree with selected events (if enabled).

---

### Concurrency model

The pipeline is designed for high throughput on multi-core machines:

- Each task (reader, calibrator, buffer, splitter, triggers, and each sorter) runs in its own thread.
- Lock-free queues are used between stages to minimize contention.
- Histograms are filled through `ThreadSafeHistograms`, so several threads can fill them safely.

---

### User sorting plugins in the pipeline

User sorting plugins are integrated at the `MTSort`/`HistManager` level:

- When a `Triggered_event` is processed, `HistManager` first fills the built-in histograms.
- Then, it calls `UserSortManager::FillEvent(event)`:
  - This forwards the event to the user-defined `UserSort` object (if one is loaded).
  - The plugin receives:
    - The complete event (all hits).
    - Implicit access to the shared histogram manager and user configuration.
- At the end of the run, `UserSortManager::Flush()` is called so plugins can finalize and write any remaining results.

See `docs/plugins.md` for details on writing and loading plugins.

---

### How CLI options map to architecture

Some key command line options directly configure internal components:

- `-C` / `--CalibrationFile`:
  - Loaded by `ConfigManager` and `UserConfiguration`.
  - Controls:
    - Detector mapping (which detector is on which channel).
    - Energy and time calibration coefficients.
    - Analysis gates and excitation-curve parameters.

- `-R` / `--RangeFile`:
  - Loaded by `ParticleRange`.
  - Used by `MTSort` to convert particle energy to thickness and to apply thickness gates.

- `-T` / `--Trigger`:
  - Passed to the trigger stage.
  - Determines which detector type is used as trigger when building events.

- `-c` / `--coincidenceTime` and `-S` / `--SplitTime`:
  - Configure the width of the coincidence window in the trigger stage.
  - Configure the time gap that defines separate clusters in the splitter.

- `-s` / `--sortType`:
  - Selects how events are built:
    - By coincidence around triggers.
    - By coincidence around a single reference detector.
    - By time gaps alone.

- `-u` / `--userSort`:
  - Points to a shared library implementing the `UserSort` interface.
  - Loaded into the `UserSortManager` used by `HistManager`.

Understanding how these options map onto the pipeline will help when tuning performance and interpreting results.

