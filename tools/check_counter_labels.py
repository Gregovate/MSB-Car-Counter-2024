"""Optional browser check. Uses intercepted local fixtures, never a live device.

Run with Playwright and a full Chromium build. For a headless shell without
extension support, --scripts-only checks the same CSS and JS in the page.
"""
from pathlib import Path
import argparse
import tempfile

LABELS = Path(__file__).resolve().parent / "MSB-Counter-IP"
FIXTURE = """<!doctype html><html><head><title>Counter</title></head>
<body style="margin:0;background:#19191a;color:white;text-align:center;font:16px Arial">
<main style="width:360px;max-width:95%;margin:36px auto">
<label for="image" style="display:block;border:1px dashed #777;border-radius:14px;padding:36px 0">
<span>Drag and drop here</span><p>or</p><span>click to select (.bin) file</span></label>
<input id="image" hidden type="file" accept=".bin">
<p>Hardware ID <span id="hardware"></span></p></main></body></html>"""


def check(browser, scripts_only):
    page = browser.new_page()
    page.set_default_timeout(3500)
    failures = []
    page.on("pageerror", lambda error: failures.append(str(error)))

    def intercept(route):
        if route.request.resource_type == "document":
            html = FIXTURE if "/update" in route.request.url else '<h1 id="title">Files</h1><div id="identity"></div>'
            route.fulfill(content_type="text/html", body=html)
        else:
            route.abort()

    # Intercept every request before navigating. All fixture content is local.
    browser.route("**/*", intercept)
    badge = page.locator("#msb-counter-destination")

    def open_page(url):
        page.goto(url)
        if scripts_only:
            page.add_style_tag(path=LABELS / "labels.css")
            page.add_script_tag(path=LABELS / "labels.js")

    for last, role, other in [(30, "Gate", "Car"), (31, "Car", "Gate")]:
        ip = "192.168.3." + str(last)
        base = "http://" + ip
        open_page(base + "/")
        assert badge.get_attribute("href") == "/update" and ip in badge.inner_text()
        open_page(base + "/update")
        badge.wait_for()
        page.evaluate("document.title = 'Firmware';")
        page.locator("#hardware").evaluate("(el, id) => el.textContent=id", "esp" + other + "Counter")
        page.wait_for_function("document.querySelector('#msb-counter-destination.msb-mismatch')")
        assert page.title().startswith(f".{last} {role}") and ip in page.title()
        assert ip in badge.inner_text() and other + " firmware detected" in badge.inner_text()
        page.locator("#hardware").evaluate("(el, id) => el.textContent=id", "esp" + role + "Counter")
        page.wait_for_function("!document.querySelector('.msb-mismatch')")
        assert badge.count() == 1 and badge.inner_text() == f"Firmware update · {role} · {ip}"
        picker = page.locator("[data-msb-address]")
        assert ip in picker.evaluate("e => getComputedStyle(e, '::before').content")
        with page.expect_file_chooser() as fc:
            picker.click()
        assert fc.value.element.get_attribute("id") == "image"
        # The portal can rebuild the drop zone when changing modes.
        page.locator("label").evaluate("el => el.innerHTML='<b>click to select (.bin) file</b>'")
        picker.wait_for()
        assert page.locator("input[type=file]").count() == 1
    for url in ["http://192.168.3.30/update-other", "http://192.168.3.32/update",
                "http://192.168.3.31:8080/update", "http://192.168.3.30/storageStatus"]:
        open_page(url)
        assert badge.count() == 0
    assert not failures, failures
    print("PASS: both addresses, wrong role, redraw, native click and unrelated page exclusions")


if __name__ == "__main__":
    from playwright.sync_api import sync_playwright
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--chromium", help="Path to a Chromium executable")
    parser.add_argument("--scripts-only", action="store_true")
    args = parser.parse_args()
    with sync_playwright() as pw, tempfile.TemporaryDirectory() as profile:
        if args.scripts_only:
            app = pw.chromium.launch(executable_path=args.chromium)
            context = app.new_context()
        else:
            context = pw.chromium.launch_persistent_context(
                profile, executable_path=args.chromium, channel="chromium",
                args=[f"--disable-extensions-except={LABELS}", f"--load-extension={LABELS}"])
        try:
            check(context, args.scripts_only)
        finally:
            context.close()
            if args.scripts_only:
                app.close()
