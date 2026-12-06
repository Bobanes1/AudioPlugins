(() => {
  "use strict";

  const catalog = window.PLUGIN_CATALOG || { plugins: [], repo: "", bundles: {} };
  const plugins = catalog.plugins;
  const repoUrl = catalog.repo ? `https://github.com/${catalog.repo}` : "#";

  const OS = {
    macos:   { label: "macOS",   formats: "VST3 + AU",  hint: "Apple Silicon & Intel" },
    windows: { label: "Windows", formats: "VST3",       hint: "64-bit" },
    linux:   { label: "Linux",   formats: "VST3",       hint: "x86-64" },
  };

  const $ = (sel, root = document) => root.querySelector(sel);
  const $$ = (sel, root = document) => [...root.querySelectorAll(sel)];
  const esc = (s) => String(s ?? "").replace(/[&<>"']/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[c]));

  const state = {
    query: "",
    type: "all",
    os: localStorage.getItem("apb-os") || detectOs(),
    daw: "ableton",
  };

  function detectOs() {
    const p = (navigator.userAgentData?.platform || navigator.platform || navigator.userAgent).toLowerCase();
    if (p.includes("mac") || p.includes("iphone") || p.includes("ipad")) return "macos";
    if (p.includes("win")) return "windows";
    if (p.includes("linux") || p.includes("x11")) return "linux";
    return "windows";
  }

  function toast(msg) {
    const t = $("#toast");
    t.textContent = msg;
    t.classList.add("show");
    clearTimeout(toast.timer);
    toast.timer = setTimeout(() => t.classList.remove("show"), 2200);
  }

  async function copy(text) {
    try {
      await navigator.clipboard.writeText(text);
    } catch {
      const ta = document.createElement("textarea");
      ta.value = text;
      document.body.append(ta);
      ta.select();
      document.execCommand("copy");
      ta.remove();
    }
    toast("In die Zwischenablage kopiert");
  }

  const typeLabel = (p) => (p.type === "instrument" ? "Instrument" : "Effekt");
  const downloadIcon = '<svg viewBox="0 0 24 24"><path d="M12 4v11m0 0-4.5-4.5M12 15l4.5-4.5M5 19h14"/></svg>';

  function shot(p, cls = "") {
    const knobs = Array.from({ length: Math.min(5, (p.parameters || []).length) }, () => "<i></i>").join("");
    return `<img class="${cls}" src="img/${esc(p.id)}.png" alt="Oberfläche von ${esc(p.name)}" loading="lazy"
              onerror="this.replaceWith(Object.assign(document.createElement('div'),{className:'mock',innerHTML:'${knobs}'}))">`;
  }

  // ---------------------------------------------------------------- Statistik
  function renderStats() {
    const fx = plugins.filter((p) => p.type !== "instrument").length;
    const inst = plugins.length - fx;
    $("#stats").innerHTML = [
      [plugins.length, "Plugins"],
      [fx, "Effekte"],
      [inst, "Instrumente"],
      ["VST3 · AU", "Formate"],
    ].map(([v, l]) => `<div class="stat"><b>${esc(v)}</b><span>${esc(l)}</span></div>`).join("");
  }

  // ---------------------------------------------------------------- Katalog
  function matches(p) {
    if (state.type !== "all" && p.type !== state.type) return false;
    if (!state.query) return true;
    const hay = [p.name, p.category, p.description, ...(p.tags || []), ...(p.parameters || []).map((x) => x.name)].join(" ").toLowerCase();
    return state.query.toLowerCase().split(/\s+/).every((w) => hay.includes(w));
  }

  function renderGrid() {
    const list = plugins.filter(matches);
    $("#empty").hidden = list.length > 0;
    $("#grid").innerHTML = list.map((p) => `
      <article class="card" style="--c:${esc(p.color || "#7c9cff")}">
        <div class="card-shot" data-open="${esc(p.id)}" title="Details anzeigen">${shot(p)}</div>
        <div class="card-body">
          <div class="card-title">
            <h3>${esc(p.name)}</h3>
            <span class="badge">${esc(p.category || typeLabel(p))}</span>
          </div>
          <p>${esc(p.description)}</p>
          <div class="tags">${(p.tags || []).map((t) => `<span class="tag">${esc(t)}</span>`).join("")}</div>
          <div class="meta">
            <span>${typeLabel(p)}</span>
            <span>${(p.parameters || []).length} Regler</span>
            <span>v${esc(p.version || "1.0.0")}</span>
          </div>
        </div>
        <div class="card-foot">
          <a class="btn btn-primary" href="${esc(p.downloads[state.os])}">${downloadIcon} ${OS[state.os].label}</a>
          <button class="btn" data-open="${esc(p.id)}">Details</button>
        </div>
      </article>`).join("");
  }

  // ---------------------------------------------------------------- Details
  function formatRange(prm) {
    if (prm.type === "choice") return (prm.choices || []).join(" · ");
    if (prm.type === "bool") return "An / Aus";
    const u = prm.unit ? ` ${prm.unit}` : "";
    return `${prm.min} – ${prm.max}${u}`;
  }

  function formatDefault(prm) {
    if (prm.type === "choice") return (prm.choices || [])[prm.default || 0] ?? "";
    if (prm.type === "bool") return prm.default ? "An" : "Aus";
    return `${prm.default}${prm.unit ? " " + prm.unit : ""}`;
  }

  function openDetails(id) {
    const p = plugins.find((x) => x.id === id);
    if (!p) return;
    const dlg = $("#details");
    dlg.style.setProperty("--c", p.color || "#7c9cff");
    $("#details-body").innerHTML = `
      <div class="d-head">
        <div>
          <h2>${esc(p.name)}</h2>
          <span class="badge">${esc(typeLabel(p))} · ${esc(p.category || "")}</span>
        </div>
        <button class="d-close" aria-label="Schließen">×</button>
      </div>
      <div class="d-shot">${shot(p)}</div>
      <div class="d-sec"><p style="margin:0;color:var(--dim)">${esc(p.description)}</p></div>
      <div class="d-sec">
        <h3>Download</h3>
        <div class="dl-grid">
          ${Object.entries(OS).map(([k, o]) => `
            <a class="dl ${k === state.os ? "current" : ""}" href="${esc(p.downloads[k])}">
              <b>${o.label}</b><span>${o.formats} · ${o.hint}</span>
            </a>`).join("")}
        </div>
      </div>
      <div class="d-sec">
        <h3>Regler</h3>
        <table class="params">
          <thead><tr><th>Name</th><th>Bereich</th><th>Standard</th><th>Funktion</th></tr></thead>
          <tbody>
            ${(p.parameters || []).map((x) => `
              <tr><td>${esc(x.name)}</td><td>${esc(formatRange(x))}</td><td>${esc(formatDefault(x))}</td><td class="desc">${esc(x.description || "")}</td></tr>`).join("")}
          </tbody>
        </table>
      </div>
      <div class="d-sec" style="padding-bottom:24px">
        <a class="btn btn-small" href="${esc(p.source)}" target="_blank" rel="noopener">Quellcode ansehen</a>
        <a class="btn btn-small" href="#installation" data-close>Installationsanleitung</a>
      </div>`;
    dlg.showModal();
  }

  // ---------------------------------------------------------------- Installation
  const INSTALL = {
    ableton: {
      title: "Ableton Live",
      steps: {
        macos: [
          'ZIP herunterladen und entpacken.',
          '<b>.vst3</b> nach <span class="path">~/Library/Audio/Plug-Ins/VST3</span> und <b>.component</b> nach <span class="path">~/Library/Audio/Plug-Ins/Components</span> kopieren (Finder → „Gehe zu“ → „Gehe zum Ordner …“).',
          'Einmalig die macOS-Sperre aufheben (siehe Hinweis unten).',
          'In Live: <b>Einstellungen → Plug-Ins</b> → „VST3 Plug-In System-Ordner verwenden“ und „Audio Units verwenden“ aktivieren → <b>Neu scannen</b>.',
          'Im Browser unter <b>Plug-Ins → AudioPlugins</b> finden und auf eine Spur ziehen.',
        ],
        windows: [
          'ZIP herunterladen und entpacken.',
          'Den Ordner <b>.vst3</b> nach <span class="path">C:\\Program Files\\Common Files\\VST3</span> kopieren.',
          'In Live: <b>Optionen → Einstellungen → Plug-Ins</b> → „VST3 Plug-In System-Ordner verwenden“ aktivieren → <b>Neu scannen</b>.',
          'Im Browser unter <b>Plug-Ins → AudioPlugins</b> finden und auf eine Spur ziehen.',
        ],
        linux: ['Ableton Live gibt es nicht für Linux – nutze z.B. Bitwig oder Reaper (siehe „Andere DAWs“).'],
      },
    },
    logic: {
      title: "Logic Pro",
      steps: {
        macos: [
          'ZIP herunterladen und entpacken.',
          'Die Datei <b>.component</b> (Audio Unit) nach <span class="path">~/Library/Audio/Plug-Ins/Components</span> kopieren. Logic nutzt nur Audio Units – die .vst3 wird hier nicht gebraucht.',
          'Einmalig die macOS-Sperre aufheben (siehe Hinweis unten).',
          'Logic Pro neu starten – neue Plugins werden beim Start automatisch geprüft. Falls nicht: <b>Logic Pro → Einstellungen → Plug-in-Manager</b> → Plugin auswählen → „Auswahl erneut prüfen“.',
          'Effekte: im Kanalzug unter <b>Audio FX → Audio Units → AudioPlugins</b>. Instrumente: im Instrument-Slot unter <b>AU-Instrumente → AudioPlugins</b>.',
        ],
        windows: ['Logic Pro läuft nur auf dem Mac. Wähle oben „macOS“ oder eine andere DAW.'],
        linux: ['Logic Pro läuft nur auf dem Mac. Wähle oben „macOS“ oder eine andere DAW.'],
      },
    },
    fl: {
      title: "FL Studio",
      steps: {
        macos: [
          'ZIP herunterladen und entpacken.',
          '<b>.vst3</b> nach <span class="path">~/Library/Audio/Plug-Ins/VST3</span> kopieren (optional auch die <b>.component</b> nach <span class="path">~/Library/Audio/Plug-Ins/Components</span>).',
          'Einmalig die macOS-Sperre aufheben (siehe Hinweis unten).',
          'In FL Studio: <b>Options → Manage plugins</b> → <b>Find installed plugins</b> klicken.',
          'Effekte im <b>Mixer</b> in einen freien Slot laden, Instrumente über <b>Channel Rack → +</b> hinzufügen.',
        ],
        windows: [
          'ZIP herunterladen und entpacken.',
          'Den Ordner <b>.vst3</b> nach <span class="path">C:\\Program Files\\Common Files\\VST3</span> kopieren.',
          'In FL Studio: <b>Options → Manage plugins</b> → <b>Find installed plugins</b> klicken.',
          'Effekte im <b>Mixer</b> in einen freien Slot laden, Instrumente über <b>Channel Rack → +</b> hinzufügen.',
        ],
        linux: ['FL Studio gibt es nicht für Linux – nutze z.B. Bitwig oder Reaper (siehe „Andere DAWs“).'],
      },
    },
    other: {
      title: "Andere DAWs (Bitwig, Reaper, Cubase, Studio One …)",
      steps: {
        macos: [
          '<b>.vst3</b> nach <span class="path">~/Library/Audio/Plug-Ins/VST3</span> kopieren, <b>.component</b> nach <span class="path">~/Library/Audio/Plug-Ins/Components</span>.',
          'Einmalig die macOS-Sperre aufheben (siehe Hinweis unten).',
          'In der DAW nach neuen Plugins suchen lassen (meist unter Einstellungen → Plug-ins → Neu scannen).',
        ],
        windows: [
          'Den Ordner <b>.vst3</b> nach <span class="path">C:\\Program Files\\Common Files\\VST3</span> kopieren.',
          'In der DAW nach neuen Plugins suchen lassen (meist unter Einstellungen → Plug-ins → Neu scannen).',
        ],
        linux: [
          'Den Ordner <b>.vst3</b> nach <span class="path">~/.vst3</span> kopieren.',
          'In Bitwig, Reaper oder Ardour die Plugins neu scannen.',
        ],
      },
    },
  };

  function renderInstall() {
    const d = INSTALL[state.daw];
    const steps = d.steps[state.os];
    let html = `<h3>${esc(d.title)} · ${OS[state.os].label}</h3><ol>${steps.map((s) => `<li>${s}</li>`).join("")}</ol>`;
    if (state.os === "macos" && steps.length > 1) {
      const cmd = 'xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/VST3/*.vst3 ~/Library/Audio/Plug-Ins/Components/*.component';
      html += `<div class="note"><b>macOS-Hinweis:</b> Die Plugins sind nicht von Apple notarisiert. Damit macOS sie nicht blockiert,
        einmalig im Terminal ausführen:
        <span class="codeblock">${esc(cmd)}<button class="btn btn-small" data-copy="${esc(cmd)}">Kopieren</button></span></div>`;
    }
    $("#install-content").innerHTML = html;
  }

  // ---------------------------------------------------------------- Plugin-Ideen
  function toId(name) {
    const words = name.normalize("NFKD").replace(/[^\w\s]/g, "").trim().split(/\s+/).filter(Boolean);
    return words.map((w) => w[0].toUpperCase() + w.slice(1)).join("") || "MeinPlugin";
  }

  function buildPrompt() {
    const f = new FormData($("#idea-form"));
    const name = (f.get("name") || "").trim() || "Mein Plugin";
    const type = f.get("type") === "instrument" ? "Instrument (spielbar per MIDI)" : "Effekt";
    const lines = [
      `Erstelle ein neues Audio-Plugin für dieses Repository:`,
      ``,
      `Name: ${name}  (Ordner/ID: ${toId(name)})`,
      `Art: ${type}`,
      `Kategorie: ${f.get("category")}`,
      `Akzentfarbe: ${f.get("color")}`,
      ``,
      `Beschreibung:`,
      (f.get("description") || "").trim() || "(bitte beschreiben)",
    ];
    const controls = (f.get("controls") || "").trim();
    if (controls) lines.push("", `Gewünschte Regler: ${controls}`);
    const ref = (f.get("reference") || "").trim();
    if (ref) lines.push("", `Inspiration: ${ref}`);
    lines.push(
      "",
      "Bitte halte dich an CLAUDE.md: Plugin mit scripts/new_plugin.py anlegen, Parameter in plugin.json definieren, " +
      "DSP-Code implementieren, lokal bauen und mit dem PluginTester prüfen, dann pushen – der automatische Build " +
      "erstellt die Downloads für Windows, macOS (VST3 + AU) und Linux."
    );
    return { name, text: lines.join("\n") };
  }

  function renderPrompt() {
    const { name, text } = buildPrompt();
    $("#prompt").textContent = text;
    const issue = new URL(`${repoUrl}/issues/new`);
    issue.searchParams.set("title", `Neues Plugin: ${name}`);
    issue.searchParams.set("body", text);
    $("#issue-link").href = issue.toString();
  }

  // ---------------------------------------------------------------- Events
  function setOs(os) {
    state.os = os;
    localStorage.setItem("apb-os", os);
    $$("#os-select button").forEach((b) => b.classList.toggle("active", b.dataset.os === os));
    $("#bundle-btn").href = catalog.bundles?.[os] || "#";
    $("#bundle-btn").innerHTML = `${downloadIcon} Alle Plugins laden (${OS[os].label})`;
    renderGrid();
    renderInstall();
  }

  $("#search").addEventListener("input", (e) => { state.query = e.target.value.trim(); renderGrid(); });
  $("#type-filter").addEventListener("click", (e) => {
    const b = e.target.closest("[data-type]");
    if (!b) return;
    state.type = b.dataset.type;
    $$("#type-filter .chip").forEach((c) => c.classList.toggle("active", c === b));
    renderGrid();
  });
  $("#os-select").addEventListener("click", (e) => { const b = e.target.closest("[data-os]"); if (b) setOs(b.dataset.os); });
  $("#daw-tabs").addEventListener("click", (e) => {
    const b = e.target.closest("[data-daw]");
    if (!b) return;
    state.daw = b.dataset.daw;
    $$("#daw-tabs .tab").forEach((t) => t.classList.toggle("active", t === b));
    renderInstall();
  });
  document.addEventListener("click", (e) => {
    const open = e.target.closest("[data-open]");
    if (open) openDetails(open.dataset.open);
    const cp = e.target.closest("[data-copy]");
    if (cp) copy(cp.dataset.copy);
    if (e.target.closest(".d-close, [data-close]")) $("#details").close();
  });
  $("#details").addEventListener("click", (e) => { if (e.target === e.currentTarget) e.currentTarget.close(); });
  $("#idea-form").addEventListener("input", renderPrompt);
  $("#copy-prompt").addEventListener("click", () => copy($("#prompt").textContent));

  // ---------------------------------------------------------------- Start
  $("#repo-link").href = repoUrl;
  const built = catalog.generatedAt ? new Date(catalog.generatedAt).toLocaleString("de-DE", { dateStyle: "medium", timeStyle: "short" }) : "–";
  $("#footer-info").textContent = `${plugins.length} Plugins · zuletzt aktualisiert ${built}`;
  renderStats();
  setOs(state.os);
  renderPrompt();
})();
