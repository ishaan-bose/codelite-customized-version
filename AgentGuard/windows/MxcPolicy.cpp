#include "MxcPolicy.hpp"

using json = nlohmann::json;

namespace MxcPolicy
{
std::string QuoteArg(const std::string& arg)
{
    if (!arg.empty() && arg.find_first_of(" \t\n\v\"") == std::string::npos) {
        return arg;
    }
    std::string out = "\"";
    size_t slashes = 0;
    for (const char c : arg) {
        if (c == '\\') {
            ++slashes;
            continue;
        }
        // Backslashes are special only before a quote
        out.append(c == '"' ? slashes * 2 + 1 : slashes, '\\');
        slashes = 0;
        out += c;
    }
    out.append(slashes * 2, '\\');
    return out + "\"";
}

std::string CommandLine(const std::vector<std::string>& args)
{
    // cmd.exe does not split its command line like other programs: the text after /c is taken as it is
    if (args.size() == 5 && args[1] == "/d" && args[2] == "/s" && args[3] == "/c") {
        const std::string name = args[0].substr(args[0].find_last_of("/\\") + 1);
        if (name == "cmd.exe") {
            return QuoteArg(args[0]) + " /d /s /c \"" + args[4] + "\"";
        }
    }
    std::string line;
    for (const auto& arg : args) {
        line += (line.empty() ? "" : " ") + QuoteArg(arg);
    }
    return line;
}

json Make(const Request& r)
{
    json env = json::array();
    for (const auto& [name, value] : r.env) {
        env.push_back(name + "=" + value);
    }
    json j{
        {"version", "1.0.0"},
        {"containerId", r.id},
        {"containment", "processcontainer"},
        // Only the variables of this list. Nothing of the user's own environment
        {"process",
         {{"commandLine", CommandLine(r.command)},
          {"cwd", r.cwd},
          {"env", env},
          {"inheritDefaultEnv", false},
          {"timeout", 0}}},
        {"filesystem", {{"readwritePaths", r.writable}, {"readonlyPaths", r.readonly}}},
        // Never change the rights of files on the computer to make a lock work
        {"fallback", {{"allowDaclMutation", false}}},
        {"ui", {{"disable", false}, {"clipboard", "none"}, {"injection", false}}},
    };
    if (!r.hidden.empty()) {
        j["filesystem"]["deniedPaths"] = r.hidden;
    }
    if (r.proxyPort == 0) {
        j["network"] = {
            {"egress", {{"default", "deny"}}}, {"ingress", {{"default", "deny"}, {"hostLoopback", "deny"}}}};
    } else {
        // The only way out is the gate. Windows wants "ingress allow" and "hostLoopback allow" for a gate that is a
        // normal program. The guard checks from inside that other programs of this computer are still out of reach
        j["network"] = {
            {"egress", {{"default", "deny"}}}, {"ingress", {{"default", "allow"}, {"hostLoopback", "allow"}}}};
        j["runtimeConfig"] = {{"networkProxy", "http://127.0.0.1:" + std::to_string(r.proxyPort)}};
    }
    return j;
}

bool IsProbeGood(const json& probe, bool needDenyPaths, std::string& why)
{
    const auto flag = [&probe](const char* name) {
        const auto probes = probe.find("probes");
        return probes != probe.end() && probes->value(name, false);
    };
    if (!probe.is_object() || probe.value("tier", std::string()) != "base-container") {
        why = "Windows can not make the lock. It needs Windows 11 24H2 or newer with all updates.";
        return false;
    }
    if (!flag("baseContainerSupportsIdentitylessLoopbackProxy")) {
        why = "This Windows can not close the internet except for the gate. Install all Windows updates.";
        return false;
    }
    if (needDenyPaths && !flag("baseContainerSupportsDenyPaths")) {
        why = "This Windows can not hide files inside a shared folder. Install all Windows updates.";
        return false;
    }
    const json ui = probe["probes"].value("uiCapabilities", json::object());
    for (const char* name : {"canBlockClipboardRead", "canBlockClipboardWrite", "canBlockInputInjection"}) {
        if (!ui.value(name, false)) {
            why = "This Windows can not protect the clipboard and the keyboard. Install all Windows updates.";
            return false;
        }
    }
    return true;
}
} // namespace MxcPolicy
