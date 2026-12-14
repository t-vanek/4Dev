const english = new URLSearchParams(location.search).get("lang") === "en";
const t = (cs, en) => english ? en : cs;
const one = selector => document.querySelector(selector);
const icon = name => `<svg aria-hidden="true"><use href="#${name}"/></svg>`;

if (english) {
  document.documentElement.lang = "en";
  document.title = "4Dev — Server and client for 4Story";
  document.querySelectorAll("[data-en]").forEach(node => node.textContent = node.dataset.en);
  document.querySelectorAll(".resources a:not([href*='BUILD-CMAKE']), #archive a").forEach(link => {
    link.href = link.href.replace(".md", ".en.md");
  });
  one("dialog button").ariaLabel = "Close";
}

const language = one(".language");
const menu = one("#menu");
const nav = one("#nav");
function setMenu(open) {
  menu.setAttribute("aria-expanded", open);
  nav.classList.toggle("open", open);
}
menu.onclick = () => setMenu(!nav.classList.contains("open"));
language.ontoggle = () => {
  for (const link of language.querySelectorAll("a")) link.hash = location.hash;
};
document.addEventListener("click", event => {
  if (!language.contains(event.target)) language.open = false;
  if (!menu.contains(event.target)) setMenu(false);
});
document.addEventListener("keydown", event => {
  if (event.key !== "Escape") return;
  if (language.open) one(".language summary").focus();
  if (nav.classList.contains("open")) menu.focus();
  language.open = false;
  setMenu(false);
});

const links = [...nav.querySelectorAll("a")];
function trackSection() {
  const end = window.scrollY + innerHeight >= document.documentElement.scrollHeight - 2;
  const target = links.find(link => link.hash === location.hash);
  const atBottom = target && one(target.hash).getBoundingClientRect().top >= one("header").offsetHeight - 2;
  const active = end ? (atBottom ? target : links.at(-1))
    : links.findLast(link => one(link.hash).getBoundingClientRect().top <= 110);
  for (const link of links) {
    if (link === active) link.setAttribute("aria-current", "location");
    else link.removeAttribute("aria-current");
  }
}

const topics = {
  client: t("Klient", "Client"),
  book: t("Dokumentace", "Documentation"),
  server: "Server"
};

// Keep entries newest first. The first entry in each category gets a cover on the home page.
const notes = [
  {
    topic: "client", date: "2026-12-14", anchor: "grafika-412",
    title: t("Grafika 4.12 – postavy a stíny", "Graphics 4.12 – characters and shadows"),
    summary: t("Světlo oblohy teď dopadá i na blízké postavy a výstroj získala jemnější odlesky.", "Nearby characters now pick up light from the sky, with softer highlights on equipment."),
    changes: [
      t("V moderním režimu DirectX 12 se světlo mění s pohybem postavy a se vzdáleností slábne.", "In modern DirectX 12 mode, lighting follows the character’s movements and fades with distance."),
      t("Ve stínech zůstávají vidět tenké detaily. Záhyby látky už nejsou tak tmavé.", "Shadows preserve fine details, and fabric folds look less dark."),
      t("Oprava z verze 4.11.1 zachovává při změně rozlišení směr kamery i přiblížení. Ztráta grafického zařízení stále vyžaduje restart.", "The 4.11.1 fix preserves the camera angle and zoom during resolution changes. Losing the graphics device still requires a restart.")
    ]
  },
  {
    topic: "client", date: "2026-12-14", anchor: "grafika-412",
    title: t("Kontrola balíčku pro Windows", "Windows package checks"),
    summary: t("Před nasazením klienta kontrolujeme spustitelné soubory i importovaná data.", "Client deployment now checks executables and imported data."),
    changes: [
      t("Kontrola zahrnuje všech 18 původních animací MON113.", "The checks cover all 18 original MON113 animations."),
      t("Klient už nespouští příkazy z Event.loc a nestahuje vzdálené obrázky plášťů.", "The client no longer executes commands from Event.loc or downloads remote cloak images.")
    ]
  },
  {
    topic: "book", date: "2026-12-13", file: "INSTALLATION",
    title: t("Nový instalační návod", "New installation guide"),
    summary: t("Od stažení projektu po první přihlášení vás nyní provedeme česky i anglicky.", "Follow the setup from download to first login in either Czech or English."),
    changes: [
      t("Návod vysvětluje, jak připravit zálohy databází a spustit všech pět služeb v Dockeru.", "Learn how to prepare database backups and start all five services in Docker."),
      t("Najdete v něm postup sestavení klienta i řešení běžných potíží.", "The guide covers building the client and troubleshooting common problems.")
    ]
  },
  {
    topic: "client", date: "2026-12-13", anchor: "grafika-482",
    title: t("Grafika 4.8.2 – nastavení rozhraní", "Graphics 4.8.2 – interface settings"),
    summary: t("Grafiku a rozhraní můžete nastavit přímo ve hře.", "Adjust graphics and interface options in the game."),
    changes: [
      t("V záložce Grafika zvolíte zařízení, DirectX, profil kvality a limit snímků.", "Choose a device, DirectX version, quality profile and frame cap in Graphics."),
      t("V záložce Rozhraní nastavíte seskupování jmen příšer.", "The Interface tab lets you adjust monster name grouping.")
    ]
  },
  {
    topic: "client", date: "2026-12-13", anchor: t("mereni", "notes-performance"),
    title: t("Rychlejší načítání map", "Faster map loading"),
    summary: t("Ve verzi 4.7.3 jsme zkrátili načítání cílové mapy na dvou měřených trasách.", "Version 4.7.3 reduced destination map loading times on two measured routes."),
    changes: [
      t("Samotné načtení mapy trvalo 93–110 ms místo původních 625–1 125 ms.", "Loading the map itself took 93–110 ms, down from 625–1,125 ms."),
      t("Časy nezahrnují celý teleport. Při měření jsme nezkoušeli jízdu na zvířeti.", "These measurements exclude the rest of the teleport. Mounted travel was not tested.")
    ]
  },
  {
    topic: "server", date: "2026-11-02", anchor: t("opravy", "notes-fixed"),
    title: t("Opravy úkolů v Goru", "Quest fixes in Gor"),
    summary: t("Opravili jsme značky u 40 úkolů a cíle dvou portálů v oblasti Gor.", "We fixed markers for 40 quests and two portal destinations in Gor."),
    changes: [
      t("Při kontrole 244 definic úkolů jsme opravili 80 značek pro přijetí a odevzdání úkolu.", "We reviewed 244 quest definitions and corrected 80 quest start and end markers."),
      t("Dva portály opět vedou na druhé strážní stanoviště a do úkrytu postavy Marka.", "Two portals now lead to the second guard post and Marka’s hideout."),
      t("U části obnovených misí ještě zbývá ověřit shodu s předlohou.", "Some restored missions still need to be checked against the reference.")
    ]
  },
  {
    topic: "server", date: "2026-11-02", anchor: t("opravy", "notes-fixed"),
    title: t("Ukládání postav a doručování pošty", "Character saves and mail delivery"),
    summary: t("Server zapisuje změny postav do trvalé fronty v SQL.", "The server records character changes in a persistent SQL queue."),
    changes: [
      t("Obnova zahrnuje také rozpracované úkoly a obsazená území.", "Recovery also covers active quests and captured territories."),
      t("Díky záznamům o doručení rozpozná server při opakovaném požadavku už vydanou odměnu.", "Delivery records let the server recognize rewards already issued when a request is retried.")
    ]
  }
];

const covers = { client: "mage", book: "tome", server: "valley" };
const dateFormat = new Intl.DateTimeFormat(document.documentElement.lang, { dateStyle: "long", timeZone: "UTC" });
const dateLabel = note => `<time datetime="${note.date}">${icon("calendar")}${dateFormat.format(new Date(note.date))}</time>`;
const badge = note => `<span class="badge ${note.topic}">${icon(note.topic)}${topics[note.topic]}</span>`;
const detail = one("dialog");

function showNote(note) {
  const file = note.file || "PATCHNOTES";
  const hash = note.anchor ? "#" + note.anchor : "";
  one("dialog img").src = `assets/${covers[note.topic]}.webp`;
  one("dialog .meta").innerHTML = badge(note) + dateLabel(note);
  one("#headline").textContent = note.title;
  one("dialog p").textContent = note.summary;
  one("dialog ul").replaceChildren(...note.changes.map(text => {
    const item = document.createElement("li");
    item.textContent = text;
    return item;
  }));
  one("dialog a").href = `https://github.com/t-vanek/4Dev/blob/main/${file}${t("", ".en")}.md${hash}`;
  detail.showModal();
  detail.scrollTop = 0;
}
detail.onclick = event => {
  if (event.target === detail) detail.close();
};

const featured = new Set();
for (const note of notes) {
  if (featured.has(note.topic)) continue;
  featured.add(note.topic);
  const card = document.createElement("article");
  card.innerHTML = `
    <div class="cover"><img src="assets/${covers[note.topic]}.webp" alt="">${badge(note)}</div>
    <div class="body">
      ${dateLabel(note)}
      <h3><button>${note.title}</button></h3>
      <p>${note.summary}</p>
      <span class="link">${t("Číst více", "Read more")}${icon("arrow")}</span>
    </div>`;
  card.querySelector("button").onclick = () => showNote(note);
  one("#cards").append(card);
}

function filterNotes(topic) {
  for (const filter of document.querySelectorAll(".filters button")) {
    filter.setAttribute("aria-pressed", filter.value === topic);
  }
  const matches = notes.filter(note => !topic || note.topic === topic);
  one("#updates").replaceChildren(...matches.map(note => {
    const row = document.createElement("button");
    row.innerHTML = `${dateLabel(note)}${badge(note)}<strong>${note.title}</strong>${icon("arrow")}`;
    row.onclick = () => showNote(note);
    return row;
  }));
}
for (const [topic, label] of Object.entries({ "": t("Vše", "All"), ...topics })) {
  const button = document.createElement("button");
  button.value = topic;
  button.textContent = label;
  button.onclick = () => filterNotes(topic);
  one(".filters").append(button);
}
const toggle = one("#toggle");
const originalLabel = toggle.textContent.trim();
const heading = one("#news-heading").textContent;
function setArchive(open) {
  if (open) filterNotes("");
  one("#archive").hidden = !open;
  one("#cards").hidden = open;
  one("#news-heading").textContent = open ? "Patch notes" : heading;
  toggle.setAttribute("aria-expanded", open);
  one("#toggle span").textContent = open ? t("Zpět na novinky", "Back to news") : originalLabel;
}

function syncArchive() {
  if (location.hash === "#patch-notes") setArchive(true);
  if (["", "#home", "#news"].includes(location.hash)) setArchive(false);
  trackSection();
}
toggle.onclick = () => location.hash = one("#archive").hidden ? "patch-notes" : "news";

window.addEventListener("hashchange", syncArchive);
window.addEventListener("scroll", trackSection, { passive: true });
window.addEventListener("resize", trackSection);
syncArchive();
