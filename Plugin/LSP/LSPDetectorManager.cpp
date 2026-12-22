#include "LSPDetectorManager.hpp"

#include "detectors/LSPCMakeDetector.hpp"
#include "detectors/LSPClangdDetector.hpp"
#include "detectors/LSPGoplsDetector.hpp"
#include "detectors/LSPJdtlsDetector.hpp"
#include "detectors/LSPPHPantomDetector.hpp"
#include "detectors/LSPPyRightDetector.hpp"
#include "detectors/LSPPythonDetector.hpp"
#include "detectors/LSPPythonToolsDetector.hpp"
#include "detectors/LSPRustAnalyzerDetector.hpp"
#include "detectors/LSPTypeScriptDetector.hpp"
#include "environmentconfig.h"

LSPDetectorManager::LSPDetectorManager()
{
    m_detectors.push_back(LSPDetector::Ptr_t(new LSPClangdDetector()));
    // The first detector that finds a server for Python wins, ruff is a helper
    m_detectors.push_back(LSPDetector::Ptr_t(new LSPPythonToolsDetector(PythonTools::RUFF)));
    m_detectors.push_back(LSPDetector::Ptr_t(new LSPPythonToolsDetector(PythonTools::BASEDPYRIGHT)));
    m_detectors.push_back(LSPDetector::Ptr_t(new LSPPythonDetector()));
    m_detectors.push_back(LSPDetector::Ptr_t(new LSPRustAnalyzerDetector()));
    m_detectors.push_back(LSPDetector::Ptr_t(new LSPTypeScriptDetector()));
    m_detectors.push_back(LSPDetector::Ptr_t(new LSPCMakeDetector()));
    m_detectors.push_back(LSPDetector::Ptr_t(new LSPJdtlsDetector()));
    m_detectors.push_back(LSPDetector::Ptr_t(new LSPGoplsDetector()));
    m_detectors.push_back(LSPDetector::Ptr_t(new LSPPyRightDetector()));
    m_detectors.push_back(LSPDetector::Ptr_t(new LSPPHPantomDetector()));
}

size_t LSPDetectorManager::Scan(std::vector<LSPDetector::Ptr_t>& matchers)
{
    // apply the environment before searching for the binary
    EnvSetter env;

    bool has_basedpyright = false;
    for (LSPDetector::Ptr_t detector : m_detectors) {
        if (has_basedpyright && (detector->GetName() == "python" || detector->GetName() == "pyright")) {
            continue;
        }
        LSP_DEBUG() << "LSP detector: trying" << detector->GetName();
        if (detector->Locate()) {
            LSP_DEBUG() << "  ==> " << detector->GetName() << "found";
            matchers.push_back(detector);
            has_basedpyright |= detector->GetName() == PythonTools::BASEDPYRIGHT;
        }
    }
    return matchers.size();
}
