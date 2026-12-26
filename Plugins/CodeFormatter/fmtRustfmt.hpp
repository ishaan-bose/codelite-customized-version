#pragma once

#include "GenericFormatter.hpp"

class fmtRustfmt : public GenericFormatter
{
public:
    static constexpr const char* kName = "rustfmt";
    static constexpr const char* kEditionMacro = "$(RustEdition)";

    fmtRustfmt();
    ~fmtRustfmt() override = default;
};
