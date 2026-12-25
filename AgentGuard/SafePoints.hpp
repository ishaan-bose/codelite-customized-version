#pragma once

#include <string>
#include <vector>

/// Copies of a permitted folder, in a private git store outside of it. git does the work, and it runs in a lock of its
/// own: it sees only the folder and the store, so a link in the project can not lead it anywhere else.
///
///   save <store> <folder> <label>     prints {"id": "...", "new": true}
///   list <store> <folder>             prints [{"id", "time", "label"}], the newest first
///   changes <store> <folder> <id>     prints [{"state": "M", "file": "..."}]: what changed since then
///   diff <store> <folder> <id> <file> prints the difference of one file
///   restore <store> <folder> <id>     makes a safe point of the current files first
int SafePointCommand(const std::vector<std::string>& args);
