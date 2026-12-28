### XIA2tree architecture and data flow

This document explains how data flows through `XIA2tree`, from raw XIA list-mode files on disk to ROOT histograms and TTrees, and how the main components fit together.

---

### High-level overview

At a high level, `XIA2tree`:

- Reads raw XIA list-mode data files (32-bit words from XIA digitizers), or TDR files with data from XIA modules.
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
  - `TDR::Hit_t`: the raw values of a hit from a TDR file.
  - `Entry_t`: calibrated detector hit (detector type, ID, calibrated energy, corrected time, etc.).
  - `Triggered_event`: a collection of `Entry_t` belonging to one event, plus information about which hit acted as the trigger (if any).

- **Pipeline tasks**
  - `Task::XIAReader`: reads raw XIA data from disk and produces a stream of `XIA_base_t` pointers.
  - `Task::TDRReader`: takes the place of `XIAReader` for TDR files, and produces a stream of `TDR::Hit_t`.
  - `Task::Calibrator`: converts each raw word into a calibrated `Entry_t` using `OCL::ConfigManager`.
  - `Task::Buffer`: time-orders hits within a small window set by the `time_shift` spread, dropping (and counting) hits that arrive too late.
  - `Task::Singles`: fills the singles energy spectra and the charge integrator spectrum from every entry once, and passes the entries on unchanged.
  - `Task::Splitter`: splits blocks into smaller time-contiguous clusters based on a split-time gap.
  - `Task::Triggers`: constructs events around trigger hits, using coincidence windows and sort type.
  - `Task::Pipeline`: makes and connects the tasks from `Buffer` to the analysis steps. It is the same for files and live data.
  - `Task::StepTask`: runs one or more analysis steps (`Task::EventStep`) on the triggered events: the tree writer, the user plugin, and the built-in histograms.

- **ROOT output** (written with NoROOTo, without ROOT)
  - `Histograms` / `OCL::Histogram` (external library): histogram container; its `RootWriter` writes the histograms to the ROOT file.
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
XIAReader  ->  Calibrator  ->  Buffer  ->  Singles  ->  Splitter  ->  Triggers  ->  analysis steps
```

- Each arrow represents a concurrent queue.
- The first hops carry one item per raw entry (`XIAQueue_t`, `EntryQueue_t`). They are `BatchedQueue`s: the producer
  hands over 1024 items at a time, so the per-item cost of the hand-off (atomics, cache traffic, wake-ups) is paid once per
  batch. Items reach the consumer when a batch is full, when the producer calls `flush()`, or when the queue is finished.
  A task flushes its output whenever it has to wait for input, so nothing is held back while the input is quiet. The later hops carry whole events and
  use `SPSCBlockingQueue` directly.
- All tasks run in parallel in a `ThreadPool`, so reading, calibration, event building and histogram filling can overlap.

#### 3. XIAReader: reading raw data

- **Input**: list of files passed via `-i`.
- **Output**: queue of `const XIA_base_t*`.

For each file:

- The data file is memory-mapped into virtual memory.
- `XIAReader` scans the mapped region and, for each XIA event word/header, enqueues a pointer to it in its output queue.
- The task can run with or without progress UI, but its logical output is the same: a stream of raw XIA words.

For TDR files, `TDRReader` does this step and produces `TDR::Hit_t`. Its parser (`TDR::Parser`):

- Puts together the energy and CFD items of a hit, also across blocks, but not where blocks are missing.
- Hands out hits in the order of their energy items, which is the time order.
- Finds the full timestamp. An item has only the lowest 28 bits, which roll over every 2.7 s (100 MHz). The rest comes from the SYNC items of the module, but the first hits after a rollover come before the next SYNC. The parser therefore takes the timestamp closest to the last known time of the module.

#### 4. Calibrator: raw → calibrated hits

- **Input**: queue of `const XIA_base_t*` from `XIAReader`, or of `TDR::Hit_t` from `TDRReader` (`TDRCalibrator`). Both go through the same calibration.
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

#### 9. Analysis steps

- **Input**: the events from the trigger stage.
- **Output**: filled histograms and, optionally, a TTree.

What happens to an event after the trigger is split into steps, each an `EventStep` (`Tasks/EventStep.h`):

- `Process(event)` looks at the event and returns `false` to drop it, so that later steps do not see it.
- Every step has its own histograms, which are written to the output file at the end.
- A step does not know which thread it runs in, or which steps come before and after it.

The steps, in the order they see the events:

| Step | Does | Drops |
|---|---|---|
| `TreeWriter` (with `-t`) | Writes every event to the tree `ocl_events` | nothing |
| `UserSortStep` (with `-u`) | Gives every event to the plugin | nothing |
| `Coincidence` | Energy, time and multiplicity spectra per detector type, in `coincidence/<det>` | events where the CFD of the trigger failed |
| `ParticleAnalysis` | ΔE–E, thickness, excitation energy and particle–γ spectra | all but useful particle–γ events: a ΔE trigger, exactly one ΔE and one E hit in that telescope, inside the particle gate, and a LaBr hit in the prompt or background time gate |

`StepTask` (`Tasks/StepTask.h`) runs a group of steps in one thread, and `ConnectSteps` connects the groups with queues. `Pipeline.cpp`
makes the list of groups, so adding, removing or moving a step, or giving it its own thread, is done there and not in the step. The
environment variable `XIA_MODE` picks one of these:

```text
chain (default)  Trigger ═▶ [ TreeWriter ] ═▶ [ UserSort ─▶ Coincidence ─▶ ParticleAnalysis ]
threads          Trigger ═▶ [ TreeWriter ] ═▶ [ UserSort ] ═▶ [ Coincidence ] ═▶ [ ParticleAnalysis ]
sorter           Trigger ═▶ [ Sorter ]

═▶ queue to another thread    ─▶ function call in the same thread
```

An event that the first step of the next group would not use (`Accepts` returns `false`; for `ParticleAnalysis`, any event without
a ΔE trigger) is not put in the queue. `Sorter` is the code from before the split: it does everything in one class, `HistManager`.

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

- Each task (reader, calibrator, buffer, singles, splitter, trigger, and each group of analysis steps) runs in its own thread.
- Lock-free queues are used between stages to minimize contention.
- Every analysis step has its own histograms, filled by one thread only. It holds a lock while it fills them, so that another
  thread can read them during the sort with `ReadHistograms`. Nobody else takes the lock in `XIA2tree`, so it costs little.

---

### Using the sort in another program

`main.cpp` only reads the files, calibrates, and writes the output. Everything between is in `Task::Pipeline`
(`Tasks/Pipeline.h`), from the Buffer to the analysis steps. Another program, such as an online sort, can use it to get exactly
the same histograms. Add this repository with `add_subdirectory`, FetchContent or CPM, and link to `OCL::Sort`. The programs, the
example plugins and the packaging are then left out, unless `XIA2TREE_BUILD_PROGRAMS` is `ON`.

```cpp
Task::EntryQueue_t input;
Task::PipelineOptions options;
options.histograms_3d = false; // saves 12 GB of memory
Task::Pipeline pipeline(input, calibration, configuration, options);
for ( auto *task : pipeline.GetTasks() )
    threads.emplace_back([task]{ task->Run(); });

// For every block of data:
if ( calibration.keep(raw) )
    input.push(calibration(raw));
input.flush(); // at the end of the block

// From any thread, at any time:
pipeline.ReadHistograms([](Histograms &histograms){ /* copy what is needed */ });

// At the end of the run:
input.mark_as_finish(); // and join the threads
```

- Make a new `Pipeline` for every run: the clocks start at 0 again, and the Buffer drops entries that are older than what it has
  passed on.
- Filling waits while a reader looks at the histograms, so copy what is needed and do slow work afterwards.
- The Buffer and the Splitter hold on to the newest hits until later ones arrive, because more could belong to them.

---

### User sorting plugins in the pipeline

With `-u`, the step `Task::UserSortStep` gives every event to the plugin with `UserSortManager::FillEvent(event)`. It comes before the
filters, so a plugin gets all events whatever the trigger is. The plugin fills histograms in the step's own `Histograms`, and can read
the user configuration.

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
  - Used by `ParticleAnalysis` to convert particle energy to thickness and to apply thickness gates.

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

