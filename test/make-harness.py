"""Builds test/harness.html: the mod's script against a fake Windhawk shell.

Usage: python -I make-harness.py <output of `windhawk-cli --json mod list`>
"""
import json
import pathlib
import sys

here = pathlib.Path(__file__).parent
source = (here.parent / "home-redesign.wh.cpp").read_text(encoding="utf-8")
script = source.split('LR"JS(', 1)[1].split(')JS";', 1)[0]
listing = json.loads(pathlib.Path(sys.argv[1]).read_text(encoding="utf-8-sig"))["data"]["mods"]

installed = {
    m["id"]: {
        "metadata": {k: m.get(k) for k in ("name", "description", "version", "author")},
        "config": m["config"],
        "latestVersion": "99.0" if m["id"] in [x["id"] for x in listing[:2]] else m["version"],
    }
    for m in listing
}
online = {
    "sample-taskbar": {"name": "Sample taskbar mod", "description": "A taskbar sample"},
    "sample-start": {"name": "Sample Start menu mod", "description": "A start menu sample"},
}
details = {"users": 1234}

readmes = {}
for f in pathlib.Path(r"C:/ProgramData/Windhawk/ModsSource").glob("*.wh.cpp"):
    text = f.read_text(encoding="utf-8-sig", errors="replace")
    if "==WindhawkModReadme==" in text:
        readmes[f.name[:-7]] = text.split("==WindhawkModReadme==", 1)[1].split("==/WindhawkModReadme==", 1)[0]

mock = """
const READMES = %s;
const INSTALLED = %s;
const ONLINE = %s;
window.sent = [];
let handler;
window.__TAURI__ = {
  event: { listen: async (name, fn) => { handler = fn; return () => { handler = null; }; } },
  core: { invoke: async (command, { envelope }) => {
    window.sent.push(envelope);
    const { command: c, data, messageId } = envelope;
    const reply = {
      getModSourceData: () => ({ modId: data.modId, data: { readme: READMES[data.modId] || null } }),
      getRepositoryModSourceData: () => ({ modId: data.modId, data: { readme: null } }),
      getInstalledMods: () => ({ installedMods: structuredClone(INSTALLED) }),
      enableMod: () => { INSTALLED[data.modId].config.disabled = !data.enable;
        return { modId: data.modId, enabled: data.enable, succeeded: true }; },
      getFeaturedMods: () => ({ featuredMods: ONLINE }),
      getRepositoryMods: () => ({ mods: Object.fromEntries(Object.entries(ONLINE)
        .map(([id, v]) => [id, { repository: v }])) }),
    }[c]();
    setTimeout(() => handler({ payload: { type: 'reply', command: c, messageId, data: reply } }), 20);
  } },
};
window.port = new EventTarget();
""" % (
    json.dumps(readmes).replace("</", "<\\/"),
    json.dumps(installed),
    json.dumps({k: {"metadata": v, "details": details} for k, v in online.items()}),
)

page = (
    '<!doctype html><meta charset="utf-8"><title>harness</title>'
    '<body style="background:#202020">\n<script>' + mock + "</script>\n<script>\n"
    "(function (windhawkExtension) {\nconst ACCENT = { dark: '#4cc2ff', light: '#0067c0' };\n"
    "const SETTINGS = { windows11Style: true, screenshots: true, featured: true };\n"
    + script
    + "\n}).call(window, window.port);\n</script>\n"
)
(here / "harness.html").write_text(page, encoding="utf-8")
print(len(installed), "installed mods")
