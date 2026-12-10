# Chiroprinter

Chiroprinter helps library catalogers print book spine labels from Koha. Scan a batch of item barcodes, choose a matching template for each item, review the populated labels, and print them together through the system print dialog.

## Run on Omarchy

Install CMake, a C++17 compiler, Qt 6 Base, Qt 6 Declarative, and Qt SVG. From the repository root:

```sh
bin/test
./build/chiroprinter
```

Choose **Try a sample** to try the review workflow without a Koha connection. Use **Branches** and **Templates** to set up reusable labels.

## Set up Koha

1. Open **SIP settings** and enter the shared server hostname, port, institution code, SIP username, and password. All branches use this connection. Add your branches under **Branches**. The connection details, branches, and templates are saved for the current OS user. Enter the SIP password again after restarting the app.
2. Ask the Koha administrator which fields the SIP Item Information reply exposes. The app uses SIP2 login (`93`) and Item Information (`17`) over TCP, with UTF-8, pipe-separated fields, and carriage-return termination. Enable **Use TLS** for a TLS endpoint and **Use SIP checksums** when the account requires them. Use plain TCP only on a trusted network or through an encrypted tunnel. Koha can optionally update the last-seen date on Item Information requests according to its SIP account settings.
3. Map the call number if Koha does not already return it. The starter template expects `CS`. In a Koha version using XML configuration, the administrator can add an item-field mapping such as `<item_field field="CS" code="itemcallnumber" />` to the SIP account. For shelving location, use the actual code supplied by the account. For example, a custom `ZL` field can carry `location`. `AQ` and `AP` are the permanent and current locations as configured by Koha.
4. In **Templates**, create a label and set its physical size in millimeters. Each line can use fixed text, a common SIP field, or a custom code. Set the font family, size, and weight independently. **Split words** places each whitespace-separated part on its own line. Add and reorder lines as needed.
5. Optionally set a filter by entering a SIP field and an exact value. The comparison ignores case. Blank filters make a template available for any item scanned under the selected branch. Use **Clone** to make an independent copy in another branch and adjust its filter or formatting there.

To remove a branch, open **Branches**, select **Delete…** next to it, and confirm. Deleting a branch also deletes its templates. Copies in other branches are retained.

Upgrading from an earlier build keeps existing templates with their branches. If multiple SIP connections were configured, the first profile with a server address supplies the shared settings. Review those settings before scanning.

See the [Koha SIP2 manual](https://koha-community.org/manual/latest/en/html/apis_protocols.html#sip2) for server and account setup.

## Review and print

1. Set the scanner to act as a keyboard and send Enter after each barcode. When the queue is ready, select **Submit to Koha**. The app looks up each barcode and displays its title and Koha locations.
2. Choose a matching template from each item's dropdown. If a lookup fails or an item has no matching templates, correct the SIP settings or branch templates and retry, or remove that item from the batch.
3. Select **Review labels**. Check each preview and make any final edits. These edits apply to this batch. If Koha omits a field, you can fill it in during review.
4. Select **Print batch** to send all reviewed labels in scan order as one print job. Use **New batch** to clear the queue and start again.

Chiroprinter prints one label per page at actual size, at the top-left of the printer’s available area, with a 2 mm design inset. The batch uses one stock size. If labels in the batch have different dimensions, choose stock big enough for the largest width and height. Test the first job on the target stock before production use.

| Shortcut | Action |
| --- | --- |
| Enter | Add the barcode to the queue |
| Ctrl+L | Focus and select the barcode |
| Ctrl+P | Open the batch print dialog from review |
| Ctrl+Q | Quit |
| F1 | Show shortcuts |

## Build on Windows

Use Qt 6.8 or later for MSVC 2022, Visual Studio Build Tools, CMake, and Ninja. Run these from a Visual Studio developer prompt with Qt's `bin` directory on `PATH`.

```powershell
qt-cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
windeployqt --release --qmldir src build\chiroprinter.exe
```

Run `build\chiroprinter.exe`. For distribution, deploy into a clean folder and test on a Windows machine without a Qt development installation. Use the Windows printer driver's stock and margin settings. [Qt Windows deployment documentation](https://doc.qt.io/qt-6/windows-deployment.html)
