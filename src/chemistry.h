#pragma once
#include <QString>

// Turns the chemical notation of the mhchem package into TeX math.
namespace chemistry
{
// \ce{2 H2 + O2 -> 2 H2O}
QString equation(const QString& text);
// \pu{1.2e3 kJ mol-1}
QString units(const QString& text);
} // namespace chemistry
