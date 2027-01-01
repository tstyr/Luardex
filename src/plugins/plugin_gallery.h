#pragma once
#include "plugins/github_store.h"
#include "plugins/plugin_registry.h"
#include <map>
#include <stop_token>

// What the plugin page says about the list of published plugins, in what order it shows them, and which of the two
// kinds of fetching may run (docs/plugin-registry.md). No window, thread or request is made here.
namespace dx {
inline constexpr size_t pluginGalleryPageSize=20;

// A heading for the state of the list and, under it, what can be done next. An empty title: nothing to say.
struct PluginGalleryNotice {
    std::wstring title,next;
    bool reload{}; // Asking again can help.
    bool folder{}; // The data folder is the place to look.
};
// load: what the last fetch or the kept copy gave; loading: the server is being asked.
PluginGalleryNotice pluginGalleryNotice(const std::optional<RegistryLoad>& load,bool loading);
// The same while words are composed in the search box: the lines are written into the room that is there, so each
// stays on one line, and there is always a heading.
PluginGalleryNotice pluginGalleryNoticeWhileComposing(const std::optional<RegistryLoad>& load,bool loading);
// Why a listed plugin was not fetched, and what to do.
std::wstring pluginGalleryFailure(RegistryFailure failure,std::wstring_view error);

std::wstring pluginCategoryLabel(std::wstring_view category);
std::wstring pluginSizeLabel(unsigned long long bytes);
// The names of what is handed to a plugin, on one line.
// Those in stopped are named apart, as what the user turned off and is not handed over.
std::wstring pluginPermissionSummary(const std::vector<std::wstring>& permissions,
    const std::vector<std::wstring>& stopped={},bool english=false);

// An installed plugin, or one that is turned on although its files are gone (version empty).
struct PluginInstalled {
    std::wstring version;
    bool on{};
};
using PluginInstalledMap=std::map<std::wstring,PluginInstalled,std::less<>>;

// What can be done with a listed plugin. appUpdate: a newer version needs a newer Luardex.
enum class PluginGalleryAction { none, install, update, appUpdate };
struct PluginGalleryRow {
    const RegistryPlugin* plugin{};   // Into the index.
    const RegistryVersion* version{}; // The one to get, also while the plugin being on keeps it from being got.
    PluginGalleryAction action{};
    std::wstring state;               // Empty for one that can simply be installed.
    std::wstring reason;              // Why the newer version cannot be used, as part of state.
    bool installed{};
    bool gets() const { return version&&(action==PluginGalleryAction::install||action==PluginGalleryAction::update); }
};
// installed is null for a plugin that is not there.
PluginGalleryRow pluginGalleryRow(const RegistryPlugin& plugin,const PluginInstalled* installed,
    const PluginHostInfo& host=luardexPluginHost());

struct PluginGalleryPage {
    std::vector<PluginGalleryRow> rows;
    size_t total{},page{},pages{1}; // page is the one given, brought into range.
};
// The plugins that match, as searchPluginRegistry orders them, one page of them.
PluginGalleryPage pluginGalleryPage(const RegistryIndex& index,std::wstring_view query,std::wstring_view category,
    size_t page,const PluginInstalledMap& installed,const PluginHostInfo& host=luardexPluginHost());
// Names and values for a row that is open.
std::vector<std::pair<std::wstring,std::wstring>> pluginGalleryDetail(const PluginGalleryRow& row);

// ---- The store: the list as cards (docs/plugin-registry.md)

// A row of pluginGalleryRow for a list that can name plugins without a package: there is nothing to get then, and the
// row says so.
PluginGalleryRow pluginStoreRow(PluginGalleryRow row);
// What the page of the installed plugins says in English about such a row of a plugin that is installed.
std::wstring pluginUpdateEnglish(const PluginGalleryRow& row,const PluginInstalled& installed);
// The button of a card. installed and fetching cannot be pressed; none: there is no such button.
enum class PluginStoreButton { none, get, update, installed, fetching };
struct PluginStoreCard {
    std::wstring caption; // Author, version, size and category.
    std::wstring badge;   // Where it comes from, and whether there is a SHA-256.
    PluginStoreButton button{};
    std::wstring label;   // Of the button.
    bool ready{};         // The button can be pressed now.
};
// fetching: this plugin is being got. free: nothing else is, and no list is being read.
PluginStoreCard pluginStoreCard(const PluginGalleryRow& row,PluginTrustTier tier,bool fetching,bool free);
// Which of the rows stands large at the top: the first that can be got, or else the first. rows.size(): none.
size_t pluginStoreFeatured(const std::vector<PluginGalleryRow>& rows);
// pluginGalleryDetail with where the package comes from and what is checked, without what the card shows itself.
std::vector<std::pair<std::wstring,std::wstring>> pluginStoreDetail(const PluginGalleryRow& row,PluginTrustTier tier);
// Where the plugin shows something, one name for each place.
std::vector<std::wstring> pluginPlaces(const std::vector<std::wstring>& contributes);
// What stands over the question before a fetched package is installed. from: owner/repo and the like, or empty.
std::wstring pluginPackageOrigin(PluginTrustTier tier,bool digest,std::wstring_view from,bool replaces);
// A release of a repository that the user named: what was found, in a line or two.
std::wstring pluginReleaseLine(const GitHubRelease& release);
std::wstring pluginAssetLine(const GitHubAsset& asset);
// Why nothing was found or fetched there, and what to do.
std::wstring pluginDirectFailure(RegistryFailure failure,std::wstring_view error);
inline constexpr wchar_t pluginDirectWarning[]=
    L"GitHub Releases から直接取得します。信頼できる作者のリポジトリのみ導入してください";

// The bytes of the files below folder. Links are not followed and only so many entries are looked at.
struct PluginFolderSize {
    unsigned long long bytes{};
    bool more{}; // There is more than was counted.
};
inline constexpr size_t pluginSizeEntries=1024;
PluginFolderSize pluginFolderSize(const fs::path& folder,size_t limit=pluginSizeEntries,std::stop_token stop={});
// By id, for every plugin whose manifest loads. A cancelled scan returns no partial list.
std::map<std::wstring,PluginFolderSize> pluginInstalledSizes(const fs::path& plugins,std::stop_token stop={});

// Reading the list and fetching a listed plugin use the same folder, so only one of them runs at a time
// (plugin_registry.h). This says which may start; the threads are the caller's.
class PluginGalleryFetch {
public:
    enum class List { none, disk, server }; // disk: the kept copy and the sizes. server: asks for a new list too.
    void want(List list);
    // What to start now, or none. It counts as running until listDone().
    List start();
    // The running one ended. False: what it brings is to be dropped.
    bool listDone();
    // False while a list is read or waits, or another plugin is being fetched.
    bool startGet();
    bool getDone();
    // The page is left: nothing waits any more, and what runs is to be told to stop.
    struct Stop { bool list{},get{}; };
    Stop leave();
    // Only one of the two, where the store and the installed plugins are on screen together. True: it is to be told
    // to stop. dropServer() leaves a count of the sizes alone.
    bool dropServer();
    bool dropGet();
    bool busy() const;    // A list is being read or will be.
    bool reading() const { return wanted_!=List::none||running_!=List::none; } // Also one that nobody waits for any more.
    bool loading() const; // The server is being asked, or will be.
    bool getting() const { return getting_; }
    bool cancelling() const { return getting_&&getDropped_; } // Given up, and not yet ended.
private:
    List wanted_{},running_{};
    bool listDropped_{},getting_{},getDropped_{};
};

// Why a package cannot be added or removed just now.
std::wstring pluginBusyText(const PluginGalleryFetch& fetch);
// The two lines over the gallery while a listed plugin is fetched; both empty when none is. note says what is
// being done.
// store: it was started from the store, whose closing ends it.
std::pair<std::wstring,std::wstring> pluginGalleryProgress(const PluginGalleryFetch& fetch,std::wstring_view note,
    bool store=false);

// How the shown page takes a change that comes by itself: a new list, a fetched package or changed files.
enum class PluginPageRefresh {
    rebuild, // All of it.
    around,  // All but the search box of the gallery: its text, selection and composition stay.
    status,  // Only the line about the list: an input method composes, and new rows above the box would move it.
    wait,    // Nothing yet.
};
// box: the page has a box that is typed into. typed: it holds words that are not applied yet.
PluginPageRefresh pluginPageRefresh(bool gallery,bool box,bool focused,bool typed,bool composing);

// What the store and the page of the installed plugins remember while one of them is open.
struct PluginGalleryState {
    bool shown{};                     // The store is open on its list.
    bool direct{};                    // It is open on a repository that the user names. Never together with shown.
    bool installedShown() const { return !shown&&!direct; }
    std::wstring query,category,detail;
    size_t page{};
    std::vector<std::wstring> rows;   // The ids listed, in the order of their buttons.
    std::optional<RegistryLoad> list;
    bool asked{};                     // list is the answer to asking the server, not only the kept copy.
    bool sized{};                     // sizes are those of the files that are there.
    std::map<std::wstring,PluginFolderSize> sizes;
    PluginGalleryFetch fetch;
    // The listed plugin that is being fetched, while fetch.getting(); kept when the page is left, so that its row
    // can say why it has to wait for the cancelled fetch.
    std::wstring fetching;
    std::wstring repository;          // What is typed there for a repository.
    std::optional<GitHubInspection> release; // What was found there.
    bool checkWaiting{};              // The release is asked for once the list that is being read has come.
    // What the page has to ask for, as it is shown now: none when it has it or it is on the way.
    PluginGalleryFetch::List wanted() const;
    // Leaves what is running to end by itself; the caller stops it.
    PluginGalleryFetch::Stop leave();
    // The store closes while the installed plugins stay on screen: what was looked at in it is forgotten, and the
    // list and the sizes stay. get: what is being fetched was asked for in the store, and is given up with it.
    PluginGalleryFetch::Stop leaveStore(bool get);
};
}
