#include "SKSE/Impl/PCH.h"

// CLSSE 头必须先于任何包含 <Windows.h> 的头（core/*.h 会拉 Windows.h）
#include <SKSE/SKSE.h>
#include <spdlog/sinks/basic_file_sink.h>

#include "Cache.h"
#include "Client.h"
#include "Diagnostics.h"
#include "FormNames.h"
#include "Guard.h"
#include "Hook.h"
#include "Learned.h"
#include "Notify.h"
#include "Settings.h"

#include <memory>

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
		lg->flush_on(spdlog::level::info);
		spdlog::set_default_logger(std::move(lg));
		spdlog::flush_every(std::chrono::seconds(2));
	}

	// SKSE 的 RegisterListener 只接受无捕获函数指针，
	// 所以这里用文件级静态对象，回调里直接引用。
	struct Runtime
	{
		llmt::Settings                                 cfg;
		std::unique_ptr<llmt::Guard>                   guard;
		std::unique_ptr<llmt::CacheStore>              store;
		std::unique_ptr<llmt::Client>                  client;
	};

	Runtime g_rt;

	void OnMessage(SKSE::MessagingInterface::Message* a_msg)
	{
		switch (a_msg->type) {
		case SKSE::MessagingInterface::kDataLoaded:
		case SKSE::MessagingInterface::kPostLoadGame:
		case SKSE::MessagingInterface::kNewGame:
			llmt::Notify::Pump();
			if (g_rt.client) {
				static bool probed = false;
				if (!probed) {
					probed = true;
					g_rt.client->Probe();
				}
			}
			if (g_rt.cfg.enableFormRename && g_rt.store && g_rt.guard) {
				llmt::FormNames::TranslateAll(*g_rt.store, *g_rt.guard);
			}
			llmt::Diagnostics::Flush();
			break;
		case SKSE::MessagingInterface::kSaveGame:
			llmt::Diagnostics::Flush();
			llmt::Learned::Flush();
			break;
		default:
			break;
		}
	}
}

// SKSE 需要插件声明版本信息，否则拒绝加载（日志里表现为 handle 0）
SKSEPluginInfo(
	.Version = { 0, 1, 0, 0 },
	.Name = "LLMTranslator",
	.Author = "chen-zi-qi123",
	.RuntimeCompatibility = SKSE::VersionIndependence::AddressLibrary);

SKSEPluginLoad(const SKSE::LoadInterface* a_intfc)
{
	SKSE::Init(a_intfc);
	InitLog();
	llmt::Notify::Init(10);          // 每局最多 10 条提示

	g_rt.cfg = llmt::Settings::Load();

	if (!g_rt.cfg.ok) {
		llmt::Notify::Error(g_rt.cfg.error);
		SKSE::log::error("配置无效: {}", g_rt.cfg.error);
		return false;
	}
	if (!g_rt.cfg.enabled) {
		SKSE::log::info("disabled by ini ([General] Enabled = false)");
		return true;
	}

	SKSE::log::info("parsed ini: hook={} formRename={} lang={} model={} workers={}",
	                g_rt.cfg.enableHook, g_rt.cfg.enableFormRename,
	                g_rt.cfg.client.targetLang, g_rt.cfg.client.model, g_rt.cfg.client.workers);
	for (const auto& w : g_rt.cfg.warnings) {
		llmt::Notify::Show("LLMTranslator: " + w);
	}

	g_rt.guard  = std::make_unique<llmt::Guard>(g_rt.cfg.blacklistPath);
	g_rt.store  = std::make_unique<llmt::CacheStore>();
	g_rt.client = std::make_unique<llmt::Client>(g_rt.cfg.client,
	                                             [](std::string_view src, std::string_view dst) {
		                                             llmt::Learned::Add(src, dst);
	                                             });

	if (auto cache = llmt::Cache::Load(g_rt.cfg.databasePath)) {
		g_rt.store->Publish(std::move(cache));
		SKSE::log::info("cache ready: {} entries", g_rt.store->Snapshot()->Size());
	} else {
		SKSE::log::warn("no cache at {}", std::string(g_rt.cfg.databasePath.begin(), g_rt.cfg.databasePath.end()));
	}

	if (g_rt.cfg.diagnostics) {
		llmt::Diagnostics::Init(g_rt.cfg.diagnosticsPath, g_rt.cfg.diagnosticsMax);
	}
	llmt::Learned::Init(g_rt.cfg.learnedPath, g_rt.cfg.maxLearnedPerSession, g_rt.cfg.persistLearned);
	llmt::Learned::Load();

	if (g_rt.cfg.enableHook) {
		llmt::Hook::Install(*g_rt.store, *g_rt.client, *g_rt.guard);
	} else {
		SKSE::log::info("[hook] skipped ([General] EnableHook = false)");
	}

	if (auto* messaging = SKSE::GetMessagingInterface()) {
		messaging->RegisterListener(OnMessage);
	}

	SKSE::log::info("ready (target language: {})", g_rt.cfg.client.targetLang);
	return true;
}
