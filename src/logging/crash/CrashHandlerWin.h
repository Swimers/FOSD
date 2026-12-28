#pragma once
#include <QString>
#include "../interfaces/LoggingTypes.h"
namespace fosd::logging { class CrashHandlerWin { public: using FlushCallback=void(*)(); CrashHandlerWin()=default; ~CrashHandlerWin(); bool initialize(const QString &version={}, const LoggingSettings &settings={}, FlushCallback flush=nullptr); void shutdown(); QString dumpDirectory() const { return m_directory; } private: QString m_directory; bool m_installed=false; }; }
