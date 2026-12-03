# Optional: history in a Google Sheet

The bridge can send one row per minute (battery, inputs, outputs and more) to a Google Sheet you own.

1. Create a new Google Sheet, for example "EB3A history".
2. Extensions → **Apps Script** → delete what's there → paste [`Code.gs`](Code.gs) → Save.
3. **Deploy → New deployment** → type **Web app** → Execute as **Me**, Who has access **Anyone** → Deploy →
   allow access.
4. Copy the **Web app URL** and paste it on the bridge's page: **Settings → Export → Google Sheet**.

The Web app URL works like a password: anyone who has it can add rows to your sheet. Don't share it.
To see the sheet from the web page's "Open sheet" button, put your sheet's link in `SHEET` at the top of
`panel/web/Extras.tsx` and rebuild (see [docs/BUILD.md](../docs/BUILD.md)).
