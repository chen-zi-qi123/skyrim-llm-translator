#include "SKSE/Impl/PCH.h"
#include "Settings.h"

#include <SKSE/SKSE.h>

namespace llmt {

Settings Settings::Load()
{
    Settings s;
    // TODO(phase-2): 解析 Data\SKSE\Plugins\LLMTranslator.ini
    //   读取 [Target]Language / [LLM]* / [Cache]数据库路径
    s.client.targetLang = "zh-CN";
    return s;
}

} // namespace llmt
