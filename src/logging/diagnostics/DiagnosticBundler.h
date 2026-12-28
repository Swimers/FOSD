#pragma once
#include "../interfaces/LoggingTypes.h"
namespace fosd::logging { class DiagnosticBundler { public: static DiagnosticExportResult createBundle(const DiagnosticExportOptions&); }; }
