# Counter addresses during firmware updates

| Location | Browser tab begins with | PlatformIO custom action |
| --- | --- | --- |
| Front Gate, exit | `.30 Gate` | Gate 192.168.3.30 - Flash over Wi-Fi |
| Food Collection, entrance | `.31 Car` | Car 192.168.3.31 - Flash over Wi-Fi |

For routine updates, use the custom project action in PlatformIO. It builds the current project, checks the binary role and version, checks the device identity at the named address, sends one image and verifies a new boot. It stops before uploading if the device reports the other role. The task name is still `flash_wifi`. Reload the VS Code window if the old title remains. The label change requires no firmware upload.

## Chrome setup for the existing ElegantOTA pages

1. Open `chrome://extensions` and enable **Developer mode**.
2. Select **Load unpacked** and choose the `tools\MSB-Counter-IP` folder in one counter checkout. For example, use `C:\MSB-GitHub\MSB-Gate-Counter-2025\tools\MSB-Counter-IP`. One copy covers both addresses. Keep that directory available. Switching to a branch without the directory removes the files Chrome uses.
3. Refresh the [Gate updater](http://192.168.3.30/update) and [Car updater](http://192.168.3.31/update). Each tab starts with its last IP octet. The full destination appears above the page and at the file picker. Each File Manager also gets an address-labeled link to its own updater. Repeat on each browser profile used for updates.
4. After a change to the extension, use **Reload** on the extension card and refresh the pages. Disable or remove the extension from the same screen.

The label follows the numeric IP in the browser. Its role comes from the park address assignment. The updater's Hardware ID comes from the firmware currently running. If the opposite ID appears, the label turns amber. Verify the destination using [Gate status](http://192.168.3.30/storageStatus) or [Car status](http://192.168.3.31/storageStatus) before continuing. If the network address assignments change, update the address map and manifest together.

The extension runs only on the two HTTP counter destinations. It issues no requests, reads no firmware files and sends no uploads. It leaves the native file picker and recovery controls intact. It cannot verify a manually selected binary. If a future updater changes its English picker text, the tab and top address still work.

## Verification

Run `python -B -m unittest discover -s tests -p test_workstation_ota.py` to exercise the labels, wrong-image and wrong-device checks using a local test server. With Playwright and Chromium installed, `python tools/check_counter_labels.py` exercises browser behavior on intercepted pages. The optional `--scripts-only` mode tests the JavaScript and CSS in a browser without testing Chrome extension installation. Neither test contacts a park counter.
