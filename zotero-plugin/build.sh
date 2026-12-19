#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
DIST="$ROOT/dist"
XPI="$DIST/st-spectre-loop.xpi"
BUNDLED_NODE_ROOT="${CODEX_WORKSPACE_NODE_ROOT:-${HOME}/.cache/codex-runtimes/codex-primary-runtime/dependencies/node}"

# Work from the plugin directory wherever the script was started from: the
# Playwright probe below resolves modules from the current directory, and
# version managers such as asdf pick Node from the nearest .tool-versions.
cd "$ROOT"

if [[ -x "$BUNDLED_NODE_ROOT/bin/node" && -d "$BUNDLED_NODE_ROOT/node_modules/playwright" ]]; then
	NODE_BIN="$BUNDLED_NODE_ROOT/bin/node"
	export NODE_PATH="$BUNDLED_NODE_ROOT/node_modules${NODE_PATH:+:$NODE_PATH}"
else
	NODE_BIN="$(command -v node || true)"
	if [[ -z "$NODE_BIN" ]] || ! "$NODE_BIN" -e 'require("playwright")' >/dev/null 2>&1; then
		echo "Error: Zotero dialog tests require Node.js and Playwright." >&2
		echo "Use the bundled workspace runtime or install Playwright locally." >&2
		exit 1
	fi
fi

# test/layout.js drives the Firefox build that Playwright downloads separately
# from the npm package. Fetch it when it is missing, unless the caller points
# the test at a renderer of their own.
if [[ -z "${PLAYWRIGHT_FIREFOX_EXECUTABLE_PATH:-}" ]] \
	&& ! "$NODE_BIN" -e 'process.exit(require("fs").existsSync(require("playwright").firefox.executablePath()) ? 0 : 1)' >/dev/null 2>&1; then
	echo "Playwright's Firefox is not installed; downloading it for the dialog layout test." >&2
	PLAYWRIGHT_CLI="$("$NODE_BIN" -p 'require("path").join(require("path").dirname(require.resolve("playwright/package.json")), "cli.js")')"
	"$NODE_BIN" "$PLAYWRIGHT_CLI" install firefox
fi

"$NODE_BIN" "$ROOT/test/smoke.js"
"$NODE_BIN" "$ROOT/test/dialog.js"
"$NODE_BIN" "$ROOT/test/layout.js"

mkdir -p "$DIST"
rm -f "$XPI"

(
	cd "$ROOT"
	/usr/bin/zip -qr "$XPI" manifest.json bootstrap.js chrome.manifest content \
		-x '*/.DS_Store'
)

echo "Built $XPI"
