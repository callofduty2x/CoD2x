#ifndef GSC_STRUCT_H
#define GSC_STRUCT_H

// Settings the scripts give as fields of a structure returned by a function of CoD2x, see gsc_struct.cpp

#include <initializer_list>
#include <string>
#include <vector>

#include "cod2_script.h"

// A field the script has set
struct gscStructField_t {
    std::string name;                   // lowercase
    VariableValue value;
};

unsigned int gsc_struct_create();
void gsc_struct_return(unsigned int id);
void gsc_struct_release(unsigned int id);
unsigned int gsc_struct_getParam(unsigned int param);
std::vector<gscStructField_t> gsc_struct_getFields(unsigned int id, bool withUndefined = false);

VariableValue gsc_struct_getParamValue(unsigned int param);
std::string gsc_struct_getText(const VariableValue& value);
bool gsc_struct_getNumber(const VariableValue& value, double* number);
bool gsc_struct_parseNumber(const char* text, double* number);
bool gsc_struct_getBool(const VariableValue& value);
std::string gsc_struct_getOption(const VariableValue& value);
bool gsc_struct_readOption(const VariableValue& value, std::initializer_list<const char*> allowed, std::string* option);
bool gsc_struct_readColor(const VariableValue& value, std::string* color);
bool gsc_struct_isName(const std::string& text);

void gsc_struct_warn(const char* text);
void gsc_struct_onScriptShutdown();
void gsc_struct_patch();

#endif
