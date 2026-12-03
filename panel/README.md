# Smart Life panel for the EB3A bridge

A Tuya **Ray** panel MiniApp: the EB3A screen inside the Smart Life app (Home, History, Light, Schedule,
Settings and Device tabs). The same code, with small browser shims in `web/`, is also the bridge's own
web page.

- Upload it as your own Panel MiniApp: [docs/TUYA.md](../docs/TUYA.md#5-your-panel-the-smart-life-screen).
- Build the bridge's web page: `npm install`, then `npm run build:web` (writes `../firmware/src/dashboard_gz.h`).
- Try the web page against a running bridge: `npm run preview:web -- <bridge address>`.
- `src/devices/schema.ts` lists the Tuya functions (DPs); it must match your product.
- `src/version.ts`: set `PANEL_VERSION` to the version you type in the IDE's Upload dialogue.

Started from Tuya's panel template (MIT licence, see `LICENSE`); Ray docs:
<https://developer.tuya.com/en/miniapp/develop/ray/guide/overview>.
