// Shows index.json of the same site. Text from the list reaches the page through textContent only, and a link is
// made only for an address that has the expected form. The signature is not checked here: the application does.
"use strict";

const categories = {
  productivity: "仕事効率化", system: "システム", media: "メディア", search: "検索",
  information: "情報", developer: "開発", fun: "たのしみ",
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

function versionDetails(version) {
  const box = document.createElement("div");
  box.append(element("h3", "版 " + text(version.version)));
  const facts = document.createElement("dl");
  pair(facts, "権限", list(version.permissions).map((name) => named(permissions, name)).join("、") || "なし");
  pair(facts, "表示先", list(version.contributes).map((name) => named(places, name)).join("、") || "なし");
  if (version.minHostVersion) pair(facts, "必要な版", "Luardex " + text(version.minHostVersion) + " 以降");
  if (list(version.requires).length) pair(facts, "必要な機能", list(version.requires).join("、"));
  pair(facts, "大きさ", Number(version.size).toLocaleString("ja-JP") + " バイト");
  const digest = element("dd");
  digest.append(element("code", text(version.sha256)));
  facts.append(element("dt", "SHA-256"), digest);
  pair(facts, "公開日時", text(version.publishedAt));
  box.append(facts);
  const address = packageUrl(version.packageUrl);
  if (address) box.append(link("パッケージを入手（GitHub Releases）", address));
  else box.append(element("p", "配布 URL が正しくないため、入手できません。", "quiet"));
  return box;
}

function card(plugin) {
  const item = document.createElement("li");
  item.append(element("h2", text(plugin.name)));
  const category = named(categories, text(plugin.category));
  item.append(element("p", [text(plugin.author), category, text(plugin.license), text(plugin.id)]
    .filter(Boolean).join(" · "), "quiet"));
  item.append(element("p", text(plugin.summary)));
  if (list(plugin.tags).length) item.append(element("p", list(plugin.tags).map((tag) => "#" + tag).join(" "), "quiet"));
  const details = document.createElement("details");
  details.append(element("summary", "詳細"));
  details.append(element("p", text(plugin.description)));
  const address = homepageUrl(plugin.homepage);
  if (address) {
    const line = element("p");
    line.append(link(address, address));
    details.append(line);
  }
  const versions = Array.isArray(plugin.versions) ? plugin.versions.filter((v) => v && typeof v === "object") : [];
  for (const version of versions) details.append(versionDetails(version));
  item.append(details);
  return item;
}

function show(plugins) {
  const query = document.getElementById("query");
  const chosen = document.getElementById("category");
  const status = document.getElementById("status");
  const out = document.getElementById("plugins");
  const cards = plugins.map((plugin) => ({
    category: text(plugin.category),
    words: [plugin.name, plugin.author, plugin.summary, plugin.id, ...list(plugin.tags)].map(text).join("\n")
      .toLowerCase(),
    item: card(plugin),
  }));
  const filter = () => {
    const words = query.value.toLowerCase().split(/\s+/).filter(Boolean);
    const found = cards.filter((entry) => (!chosen.value || entry.category === chosen.value) &&
      words.every((word) => entry.words.includes(word)));
    out.replaceChildren(...found.map((entry) => entry.item));
    status.textContent = !cards.length ? "まだ載っているプラグインはありません。"
      : found.length ? found.length + " 件" : "条件に合うプラグインはありません。";
  };
  query.addEventListener("input", filter);
  chosen.addEventListener("change", filter);
  document.getElementById("filters").addEventListener("submit", (event) => event.preventDefault());
  filter();
}

async function start() {
  const status = document.getElementById("status");
  try {
    const answer = await fetch("index.json", { cache: "no-cache", credentials: "omit" });
    if (!answer.ok) throw new Error(String(answer.status));
    const index = await answer.json();
    if (index.registryVersion !== 1 || !Array.isArray(index.plugins)) throw new Error("form");
    show(index.plugins.filter((plugin) => plugin && typeof plugin === "object"));
  } catch {
    status.textContent = "一覧を読み込めませんでした。";
  }
}
void start();
