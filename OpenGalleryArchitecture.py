"""Generate the gallery developer site with WinyunqCodeSytle and open it locally."""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import webbrowser

PLUGIN = Path(__file__).resolve().parent
TOOL = "WinyunqCodeSytle"


def executables(root):
    suffix = ".exe" if os.name == "nt" else ""
    if root:
        candidates = [Path(root).expanduser()]
    else:
        candidates = [parent / TOOL for parent in list(PLUGIN.parents)[:3]]
        candidates.append(Path.home() / "Tools" / TOOL)
    for candidate in candidates:
        runtime = candidate.resolve() / ".runtime"
        server = runtime / "native" / "bin" / (TOOL + suffix)
        doxygen = runtime / "doxygen" / "bin" / ("doxygen" + suffix)
        if server.is_file() and doxygen.is_file():
            return server, doxygen
    if not root:
        server, doxygen = shutil.which(TOOL), shutil.which("doxygen")
        if server and doxygen:
            return server, doxygen
    raise RuntimeError("Install WinyunqCodeSytle (UnrealEngine5) with Install-Windows.cmd "
                       "and set WINYUNQ_CODESTYLE_ROOT to its repository directory.")


def generate(root):
    server, doxygen = executables(root)
    requests = [
        dict(id=1, method="initialize", params=dict(protocolVersion="2025-06-18",
             capabilities={}, clientInfo=dict(name="UnitGallery", version="1"))),
        dict(method="notifications/initialized", params={}),
        dict(id=2, method="tools/call", params=dict(name="Configure",
             arguments=dict(action="generate_website", audience="developer", publish=False))),
    ]
    messages = "".join(json.dumps(dict(jsonrpc="2.0", **r)) + "\n" for r in requests)
    proc = subprocess.run([server, "--project", PLUGIN, "--doxygen", doxygen], cwd=PLUGIN,
                          input=messages, stdout=subprocess.PIPE, encoding="utf-8", check=True)
    for line in proc.stdout.splitlines():
        reply = json.loads(line)
        if "error" in reply:
            raise RuntimeError(reply["error"]["message"])
        if reply.get("id") != 2:
            continue
        result = reply["result"]
        if result.get("isError"):
            raise RuntimeError(result["content"][0]["text"])
        site = result["structuredContent"]
        home = Path(site["output"]) / "developer" / "zh-CN" / "index.html"
        if site.get("status") == "generated" and home.is_file():
            return home.resolve()
    raise RuntimeError("The generator did not produce the developer home page.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tool-root", default=os.getenv("WINYUNQ_CODESTYLE_ROOT"))
    parser.add_argument("--no-open", action="store_true", help="Generate without opening a browser")
    args = parser.parse_args()
    page = generate(args.tool_root)
    print(page)
    if not args.no_open and not webbrowser.open(page.as_uri()):
        raise RuntimeError("Open the page printed above in a browser.")


if __name__ == "__main__":
    try:
        main()
    except (RuntimeError, OSError, ValueError, KeyError, subprocess.CalledProcessError) as error:
        sys.exit(str(error))
