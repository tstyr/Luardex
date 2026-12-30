// Shows index.json of the same site, or catalog.json where there is none: a list that nobody signed. Text from the list
// reaches the page through textContent only, and a link is made only for an address that has the expected form. The
// signature of index.json is not checked here: the application does.
"use strict";

const categories = {
  productivity: "仕事", system: "システム", media: "メディア", search: "検索",
  information: "情報", developer: "開発", ai: "AI", fun: "遊び",
};
const permissions = {
  "launcher:query": "ランチャー検索とアプリ一覧の入力欄に入力した語",
  "events:theme": "テーマの変更",
  "events:media": "再生中のメディア（状態、曲名、演者）",
  "events:window": "前面のアプリ（実行ファイル名）",
  "events:power": "電源の状態",
  "events:display": "画面の構成",
  "events:network": "ネットワークの状態",
  "events:apps": "開いているアプリの一覧（実行ファイル名）",
  "events:weather": "本体に設定した都市の天気（都市の名前から、おおよその場所が分かります）",
};
const places = { topbar: "トップバー", widget: "デスクトップウィジェット", panel: "展開パネル", search: "ランチャー検索" };

// The same rule as the application and Build-Registry.ps1 (tests/registry/urls.txt).
function packageUrl(value) {
  const form = /^https:\/\/github\.com\/[A-Za-z0-9-]+\/[A-Za-z0-9._-]+\/releases\/download\/[A-Za-z0-9._+-]+\/[A-Za-z0-9._+-]+$/;
  return typeof value === "string" && value.length <= 512 && form.test(value) && !value.includes("..") &&
    !value.split("/").includes(".") ? value : null;
}
function homepageUrl(value) {
  const form = /^https:\/\/[A-Za-z0-9](?:[A-Za-z0-9.-]*[A-Za-z0-9])?(?:\/[A-Za-z0-9._~!$&'()*+,;=:@%\/?#-]*)?$/;
  return typeof value === "string" && value.length <= 200 && form.test(value) ? value : null;
}

const text = (value) => (typeof value === "string" ? value : "");
const list = (value) => (Array.isArray(value) ? value.filter((item) => typeof item === "string") : []);
const named = (names, value) => (Object.prototype.hasOwnProperty.call(names, value) ? names[value] : value);

function element(tag, content, className) {
  const made = document.createElement(tag);
  if (content !== undefined) made.textContent = content;
  if (className) made.className = className;
  return made;
}
function link(label, address) {
  const made = element("a", label);
  made.href = address;
  made.rel = "noopener noreferrer";
  return made;
}
function pair(into, term, description) {
  into.append(element("dt", term), element("dd", description));
}

// owner/repo, as the page for a repository in the settings takes it.
function repositoryName(plugin, versions) {
  const form = /^[A-Za-z0-9](?:[A-Za-z0-9-]*[A-Za-z0-9])?\/[A-Za-z0-9._-]+$/;
  const first = versions.map((version) => packageUrl(version.packageUrl)).find(Boolean);
  const name = text(plugin.repository) || (first ? first.split("/").slice(3, 5).join("/") : "");
  return name.length <= 140 && form.test(name) && !name.includes("..") && !name.endsWith("/.") ? name : null;
}
function copyButton(name) {
  const made = element("button", "リポジトリをコピー", "copy");
  const label = name + " をコピー";
  made.type = "button";
  made.title = "設定の「GitHubから導入」に貼り付けられます";
  made.ariaLabel = label;
  made.addEventListener("click", async () => {
    let done = false;
    try {
      await navigator.clipboard.writeText(name);
      done = true;
    } catch { /* Not allowed here: said on the button. */ }
    made.textContent = done ? "コピーしました" : "コピーできません";
    made.ariaLabel = made.textContent;
    setTimeout(() => {
      made.textContent = "リポジトリをコピー";
      made.ariaLabel = label;
    }, 2000);
  });
  return made;
}

function versionDetails(version) {
  const box = document.createElement("div");
  box.append(element("h3", "版 " + text(version.version)));
  const facts = document.createElement("dl");
  pair(facts, "権限", list(version.permissions).map((name) => named(permissions, name)).join("、") || "なし");
  pair(facts, "表示先", list(version.contributes).map((name) => named(places, name)).join("、") || "なし");
  if (version.minHostVersion) pair(facts, "必要な版", "Luardex " + text(version.minHostVersion) + " 以降");
  if (list(version.requires).length) pair(facts, "必要な機能", list(version.requires).join("、"));
  if (version.packageUrl === undefined) {
    box.append(facts, element("p", "配布パッケージはまだ公開されていません。", "quiet"));
    return box;
  }
  pair(facts, "大きさ", Number(version.size).toLocaleString("ja-JP") + " バイト");
  const digest = element("dd");
  digest.append(text(version.sha256) ? element("code", text(version.sha256)) : "記載なし（内容の照合はできません）");
  facts.append(element("dt", "SHA-256"), digest);
  pair(facts, "公開日時", text(version.publishedAt));
  box.append(facts);
  const address = packageUrl(version.packageUrl);
  if (address) {
    const get = link("パッケージを入手（GitHub Releases）", address);
    get.className = "get";
    box.append(get);
  } else box.append(element("p", "配布 URL が正しくないため、入手できません。", "quiet"));
  return box;
}

function card(plugin, tier) {
  const item = document.createElement("li");
  const versions = Array.isArray(plugin.versions) ? plugin.versions.filter((v) => v && typeof v === "object") : [];
  const known = Object.prototype.hasOwnProperty.call(categories, text(plugin.category));
  const category = named(categories, text(plugin.category));
  const tile = element("div", category.slice(0, 1), known ? "tile " + plugin.category : "tile");
  tile.ariaHidden = "true";
  const head = element("div", undefined, "head");
  head.append(element("h2", text(plugin.name)));
  head.append(element("p", [text(plugin.author), versions.length ? "v" + text(versions[0].version) : "", category,
    text(plugin.license)].filter(Boolean).join(" ・ "), "quiet"));
  item.append(tile, head);
  const repository = repositoryName(plugin, versions);
  if (repository) item.append(copyButton(repository));

  const body = element("div", undefined, "wide");
  const badges = element("div", undefined, "badges");
  const newest = versions[0];
  badges.append(element("span", tier, "badge"), element("span", !newest || newest.packageUrl === undefined ? "配布なし"
    : text(newest.sha256) ? "SHA-256 あり" : "SHA-256 なし", "badge"));
  body.append(badges, element("p", text(plugin.summary)));
  if (list(plugin.tags).length) body.append(element("p", list(plugin.tags).map((tag) => "#" + tag).join(" "), "quiet"));
  const details = document.createElement("details");
  details.append(element("summary", "詳細"));
  details.append(element("p", text(plugin.description)));
  details.append(element("p", [text(plugin.id), repository].filter(Boolean).join(" ・ "), "quiet"));
  const address = homepageUrl(plugin.homepage);
  if (address) {
    const line = element("p");
    line.append(link(address, address));
    details.append(line);
  }
  for (const version of versions) details.append(versionDetails(version));
  body.append(details);
  item.append(body);
  return item;
}

function show(plugins, tier) {
  const query = document.getElementById("query");
  const pills = document.getElementById("categories");
  const status = document.getElementById("status");
  const out = document.getElementById("plugins");
  let chosen = "";
  const cards = plugins.map((plugin) => ({
    category: text(plugin.category),
    words: [plugin.name, plugin.author, plugin.summary, plugin.id, ...list(plugin.tags)].map(text).join("\n")
      .toLowerCase(),
    item: card(plugin, tier),
  }));
  const filter = () => {
    const words = query.value.toLowerCase().split(/\s+/).filter(Boolean);
    const found = cards.filter((entry) => (!chosen || entry.category === chosen) &&
      words.every((word) => entry.words.includes(word)));
    out.replaceChildren(...found.map((entry) => entry.item));
    status.textContent = !cards.length ? "まだ載っているプラグインはありません。"
      : found.length ? found.length + " 件" : "条件に合うプラグインはありません。";
  };
  const buttons = [["", "すべて"], ...Object.entries(categories)].map(([category, label]) => {
    const made = element("button", label);
    made.type = "button";
    made.ariaPressed = String(category === chosen);
    made.addEventListener("click", () => {
      chosen = category;
      for (const each of buttons) each.ariaPressed = String(each === made);
      filter();
    });
    return made;
  });
  pills.append(...buttons);
  query.addEventListener("input", filter);
  document.getElementById("filters").addEventListener("submit", (event) => event.preventDefault());
  filter();
}

async function read(name) {
  const answer = await fetch(name, { cache: "no-cache", credentials: "omit" });
  if (!answer.ok) throw new Error(String(answer.status));
  const index = await answer.json();
  if (!index || !Array.isArray(index.plugins)) throw new Error("form");
  return index;
}
// The list with a signature first. The other one says of itself that it has none.
async function lists() {
  try {
    const index = await read("index.json");
    if (index.registryVersion !== 1) throw new Error("form");
    return { plugins: index.plugins, tier: "公式の一覧", source: "公式の一覧（index.json）です。署名はこのページでは確かめていません。" };
  } catch { /* None here, or none that can be read. */ }
  for (const name of ["catalog.json", "../catalog.json"]) {
    try {
      const catalog = await read(name);
      if (catalog.catalogVersion !== 1) throw new Error("form");
      return {
        plugins: catalog.plugins.filter((plugin) => plugin && typeof plugin === "object")
          .map((plugin) => ({ ...plugin, versions: [plugin] })),
        tier: "GitHub 一覧・未署名",
        source: "GitHub の一覧（catalog.json）です。署名はありません。",
      };
    } catch { /* The next one. */ }
  }
  throw new Error("none");
}
async function start() {
  const status = document.getElementById("status");
  try {
    const found = await lists();
    document.getElementById("source").textContent = found.source;
    show(found.plugins.filter((plugin) => plugin && typeof plugin === "object"), found.tier);
  } catch {
    status.textContent = "一覧を読み込めませんでした。";
  }
}
void start();
