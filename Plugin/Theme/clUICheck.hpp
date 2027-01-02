#pragma once

/// The automatic check of the layout (scripts/windows/ui_check.py). When the environment variable CODELITE_UI_CHECK is
/// the path of a file, every window that is shown is looked at again and again, and each control whose text does not
/// fit into it, or whose font did not follow the zoom, is added to that file. Without the variable nothing happens
namespace clUICheck
{
void Start();
}
