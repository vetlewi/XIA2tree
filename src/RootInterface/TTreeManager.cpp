//
// Created by Vetle Wegner Ingeberg on 04/04/2023.
//

#include "TTreeManager.h"

#include <string>

using namespace Task;

namespace {

std::string BranchName(const char *name, const char *varname)
{
    return std::string(name) + "_" + varname;
}

//! ROOT leaf list "name/T", or "name[name_Mult]/T" for one value per detector entry.
std::string BranchList(const char *name, const char *varname, const bool &mult, const char &type)
{
    std::string result = BranchName(name, varname);
    if ( mult )
        result += "[" + BranchName(name, "Mult") + "]";
    return result + "/" + type;
}

//! As BranchList(), for arrays of array_size values.
std::string BranchListArray(const char *name, const char *varname, const bool &mult, const char &type, int array_size)
{
    std::string result = BranchName(name, varname);
    if ( mult )
        result += "[" + BranchName(name, "Mult") + "]";
    return result + "[" + std::to_string(array_size) + "]/" + type;
}

void make_branch(norooto::TTree &tree, const void *addr, const char *base_name, const char *varname, const bool &mult, const char &type)
{
    tree.Branch(BranchName(base_name, varname), addr, BranchList(base_name, varname, mult, type));
}

void make_branch_array(norooto::TTree &tree, const void *addr, const char *base_name, const char *varname, const bool &mult, const char &type, int array_size)
{
    tree.Branch(BranchName(base_name, varname), addr, BranchListArray(base_name, varname, mult, type, array_size));
}

} // namespace

details::TriggerEntry::TriggerEntry(norooto::TTree &tree, const bool& traces)
    : ID( ), finishflag( ), adcvalue( ), timestamp( ), energy( ), cfdfail( ), cfdcorr( ), idx( ), qdc( ), trace( )
{
    make_branch(tree, &ID, "Trigger", "ID", false, 's');
    make_branch(tree, &finishflag, "Trigger", "FinishFlag", false, 'O');
    make_branch(tree, &adcvalue, "Trigger", "ADCValue", false, 'i');
    make_branch(tree, &timestamp, "Trigger", "timestamp", false, 'L');
    make_branch(tree, &energy, "Trigger", "energy", false, 'D');
    make_branch(tree, &cfdfail, "Trigger", "CFDfail", false, 'O');
    make_branch(tree, &cfdcorr, "Trigger", "CFDcorr", false, 'D');
    make_branch(tree, &idx, "Trigger", "IDX", false, 's');
    if ( traces ) {
        make_branch_array(tree, qdc.data(), "Trigger", "QDC", false, 'i', QDC_SIZE);
        tree.Branch(BranchName("Trigger", "Trace"), &trace); // Trigger_Trace[TRACE_MAX_LENGTH]/s
    }
}

details::DetectorEntries::DetectorEntries(norooto::TTree &tree, const char *base_name, const bool& traces)
    : mult( 0 ), ID( ), finishflag( ), adcvalue( ), timestamp( ), energy( ), time( ), cfdfail( ), cfdcorr( ), qdc( ),
      trace_entries( ), trace( )
{
    make_branch(tree, &mult, base_name, "Mult", false, 'I');
    make_branch(tree, ID, base_name, "ID", true, 's');
    make_branch(tree, finishflag, base_name, "FinishFlag", true, 'O');
    make_branch(tree, adcvalue, base_name, "ADCValue", true, 'i');
    make_branch(tree, timestamp, base_name, "timestamp", true, 'L');
    make_branch(tree, energy, base_name, "energy", true, 'D');
    make_branch(tree, cfdfail, base_name, "CFDfail", true, 'O');
    make_branch(tree, cfdcorr, base_name, "CFDcorr", true, 'D');
    make_branch_array(tree, qdc, base_name, "QDC", true, 'i', QDC_SIZE);
    if ( traces ) {
        make_branch(tree, trace_entries, base_name, "Trace_entries", true, 'I');
        make_branch_array(tree, trace, base_name, "Trace", true, 's', TRACE_MAX_LENGTH);
    }
}
