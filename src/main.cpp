#include "SKSE/Impl/PCH.h"

#include "Cache.h"
#include "Client.h"
#include "Guard.h"
#include "Diagnostics.h"
#include "FormNames.h"
#include "Hook.h"
#include "Settings.h"

#include <SKSE/SKSE.h>
#include <spdlog/sinks/basic_file_sink.h>

namespace
{
	void InitLog()
	{
		auto path = SKSE::log::log_directory();
		if (!path) {
			return;
		}
		*path /= L"LLMTranslator.log";
		auto sink = std::make_shared<spdlog::sinks::basic_file_sink_mt>(path->string(), true);
		auto lg = std::make_shared<spdlog::logger>("global", std::move(sink));
		lg->set_level(spdlog::level::info);
		spdlog::set_default_logger(std::move(lg));
	}
}

SKSEPluginLoad(const SKSE::LoadInterface* a_intfc)
{
	SKSE::Init(a_intfc);
	InitLog();

	const auto cfg = llmt::Settings::Load();
	if (!cfg.enabled) {
		SKSE::log::info("disabled by ini, nothing hooked");
		return true;
	}

	static llmt::Guard guard{ cfg.blacklistPath };
	static llmt::CacheStore store;
	static llmt::Client client{ cfg.client, [&](std::string_view src, std::string_view dst) {
								  store.Publish(std::move(store.Snapshot()));   // TODO: 增量写入真实实现
								  SKSE::log::debug("learned: {} -> {}", src, dst);
							  } };

	if (auto cache = llmt::Cache::Load(cfg.databasePath)) {
		store.Publish(std::move(cache));
		SKSE::log::info("loaded {} entries from {}", store.Snapshot()->Size(),
		                std::string{ cfg.databasePath.begin(), cfg.databasePath.end() });
	} else {
		SKSE::log::warn("no database at {}, running in learn-only mode",
		               std::string{ cfg.databasePath.begin(), cfg.databasePath.end() });
	}

	if (cfg.diagnostics) {
		llmt::Diagnostics::Init(cfg.diagnosticsPath, cfg.diagnosticsMax);
	}

	llmt::Hook::Install(store, client, guard);

	// 物品名不挂钩子：在数据就绪 / 读档 / 新游戏后直接改写表单名称
	if (auto* messaging = SKSE::GetMessagingInterface()) {
		messaging->RegisterListener([](SKSE::MessagingInterface::Message* a_msg) {
			switch (a_msg->type) {
			case SKSE::MessagingInterface::kDataLoaded:
			case SKSE::MessagingInterface::kPostLoadGame:
			case SKSE::MessagingInterface::kNewGame:
				llmt::FormNames::TranslateAll(store, guard);
				llmt::Diagnostics::Flush();
				break;
			case SKSE::MessagingInterface::kSaveGame:
				llmt::Diagnostics::Flush();
				break;
			default:
				break;
			}
		});
	}

	SKSE::log::info("LLMTranslator ready (target language: {})", cfg.client.targetLang);
	return true;
}
