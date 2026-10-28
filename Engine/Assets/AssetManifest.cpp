#include "Engine/Assets/AssetManifest.h"
#include <sstream>
namespace hollow {
Result<AssetManifest> AssetManifest::Parse(std::string_view text) { AssetManifest result; std::istringstream in{std::string(text)}; std::string line; while (std::getline(in,line)) { if (line.empty()) continue; std::istringstream row(line); AssetManifestEntry e; row >> e.path >> e.type; if (e.path.empty() || e.type.empty()) return MakeError(ErrorCode::CorruptData,"Malformed asset manifest entry."); std::string dep; while(row>>dep)e.dependencies.push_back(dep); if(auto added=result.Add(std::move(e));!added)return added.GetError(); } return result; }
Result<void> AssetManifest::Add(AssetManifestEntry entry) { if(entry.path.empty()||entry.type.empty())return MakeError(ErrorCode::InvalidArgument,"Asset path and type are required."); if(Find(entry.path))return MakeError(ErrorCode::InvalidArgument,"Asset path is duplicated."); entries_.push_back(std::move(entry)); return {}; }
const AssetManifestEntry* AssetManifest::Find(std::string_view path) const noexcept { for(const auto& e:entries_)if(e.path==path)return &e; return nullptr; }
Result<std::string> AssetManifest::Save() const { std::ostringstream out; for(const auto& e:entries_){out<<e.path<<' '<<e.type;for(const auto& d:e.dependencies)out<<' '<<d;out<<'\n';}return out.str(); }
}
