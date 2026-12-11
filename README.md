# Chiroprinter

Chiroprinter helps library catalogers print book spine labels from Koha. Scan a batch of item barcodes, choose a matching template for each item, review the populated labels, and print them together through the system print dialog.

Open the question-mark button next to Settings, or press F1, for the in-app setup and printing walkthrough.

The screenshots use sample catalog records for George Orwell’s *1984*, Ray Bradbury’s *Fahrenheit 451*, and Lois Lowry’s *The Giver* in the default Dracula theme.

![Scan queue with 1984, Fahrenheit 451, and The Giver and their branch-specific template dropdowns](docs/screenshots/scan-and-templates.png)

## Run on Omarchy

Install CMake, a C++17 compiler, Qt 6 Base, Qt 6 Declarative, and Qt SVG. From the repository root:

```sh
bin/test
./build/chiroprinter
```

Use **Branches** and **Templates** to set up reusable labels.

## Connect to Koha

1. In Koha, enable the `RESTOAuth2ClientCredentials` preference and create an API key for an account with the `catalogue` permission. Use a dedicated cataloging lookup account.
2. Open the **Settings** gear and the **Koha API** tab. Enter your Koha staff HTTPS URL, client ID, and client secret. All branches use this connection. The secret is saved in Windows Credential Manager or a Linux Secret Service keyring. On Linux, install `secret-tool` (part of `libsecret` on Arch) and use an unlocked keyring.
3. Add branches under **Branches**. You can use the short Koha branch code as the branch name. Use the branch picker on the Templates page to edit a branch’s templates. Scanned items use the branch whose name matches the Home Library code Koha returns. The trash icon removes a branch and its templates after confirmation. Copies in other branches are retained.

The client obtains an OAuth2 token, queries the item by exact barcode and reads its linked MARC record. **SIP settings** remain accessible from the Koha API tab for older setups. An existing SIP configuration stays active until you save API settings. SIP can use deployment-specific custom tags and can return a stored barcode that differs from the original scan. See the [Koha REST API reference](https://api.koha-community.org/) and [SIP2 manual](https://koha-community.org/manual/latest/en/html/apis_protocols.html#sip2).

A token error mentioning an unimplemented grant means the server needs OAuth2 client credentials enabled and the OAuth2 server module installed. A denied token request calls for checking that the ID and secret belong to an active API key and that the staff API is reachable.

## Create templates

In **Templates**, choose a branch and add a label. The grid shows each template, its matching rule, and its actions. Use fixed text for prefixes, or choose an item or MARC field. Each line has its own font, size, weight, capitalization, and optional prefix or suffix. Include any spaces you want between the text and the field value. **Trim** can keep the first or last N characters or the text before or after a numbered occurrence of a delimiter. You can also use the last occurrence. The field stays intact if the requested occurrence is absent. Trimming runs before optional text and word splitting. **Split words** puts each whitespace-separated part on its own line. Dracula colors link rows to their text in the builder's preview. The review and print output use black text.

- Built-in fields cover the item call number, barcode, title, shelving location, collection, item type, copy and serial issue, author and subject names and cutters, first word of title, series and volume, publication year, and Accelerated Reader level and points from MARC 526. Fields need corresponding data on the Koha record.
- Use **Custom Koha field** for additional keys such as `ITEM.inventory_number`, `MARC.521.a`, or a SIP field code. The app uses the first nonempty occurrence of a custom MARC subfield. Accelerated Reader specifically uses a 526 marked Accelerated Reader or AR.
- Optionally filter a template by a field and value, such as **LOCATION** equals a shelving location code. Blank rules offer the template for every item in the branch. The pencil edits a template, the copy icon clones it to another branch, and the trash icon deletes it after confirmation.
- Arial Rounded MT Bold, Calibri, and Tahoma are listed in the font picker. Use Arial Rounded MT Bold at 11 pt with the extra Bold option off when the specification calls for Regular. Install licensed copies on the printing workstation for exact output. A preview message identifies fonts the workstation substitutes.

![Template builder with call-number and title fields color-matched to the preview for 1984](docs/screenshots/template-builder.png)

## Set label stock and printer

In the **Settings** gear, select **Print settings**. Choose **Inches** or **Millimeters** for label dimensions in settings, templates, and review. Switching units preserves the physical sizes. The default stock is 1.25 inches wide and 1 inch tall. Changing these dimensions provides the starting size for new templates. Edit existing templates individually to resize them. Set **Preferred printer** to open the system print dialog with that printer selected, or choose **System default**.

## Choose a theme

Open the **Settings** gear and select **Appearance**. Dracula is the default. The picker also includes Catppuccin Latte, Frappé, Macchiato, and Mocha, plus Nord and Solarized Light. Choose Latte or Solarized Light for a light theme. The choice is saved on the current workstation.

## Share branches and templates

Open the **Settings** gear, select **Share configuration**, and choose **Export…**, and check the branches to include. All branches start selected. Choose **Export selected…** to save a JSON file. On another workstation, open the same tab and choose **Import…**. Branches merge by name without regard to case. Identical templates are skipped, and a different template with the same name is added as an imported copy. The file contains branch names and templates, including per-template dimensions, without connection details, credentials, or global print settings.

## Review and print

1. Set the scanner to act as a keyboard and send Enter after each barcode. **Auto-Query** is on by default and looks up each barcode as you add it. To look up a batch together, uncheck **Auto-Query**, scan the barcodes, and select **Submit to Koha** in the bottom-right corner. The scan grid shows the title and author when available. Home Library, Item Type, and Shelving Location have separate text labels and colors alongside the template and actions. When Koha normalizes a scanned barcode, the app shows the barcode on the matching Koha record as well.
2. Choose a matching template from each item’s dropdown. Each dropdown uses the item’s Home Library and any template field rules. If a lookup fails or an item has no matching templates, check the Koha connection or branch templates and retry, or remove that item from the batch.
3. Select **Review labels**. Check each preview and make any final edits. These edits apply to this batch. If Koha omits a field, you can fill it in during review.
4. Select **Print batch** to send all reviewed labels in scan order as one print job. Use **New batch** to clear the queue and start again.

![Batch review with editable spine labels for 1984, Fahrenheit 451, and The Giver](docs/screenshots/review-labels.png)

Chiroprinter prints one label per page at actual size, at the top-left of the printer’s available area, with a 1/8-inch design inset on each side. On Windows, use the printer driver’s label stock settings in the print dialog. The batch uses one stock size. If labels in the batch have different dimensions, choose stock big enough for the largest width and height. Test the first job on the target stock before production use.

| Shortcut | Action |
| --- | --- |
| Enter | Add the barcode to the queue |
| Ctrl+L | Focus and select the barcode |
| Ctrl+P | Open the batch print dialog from review |
| Ctrl+Q | Quit |
| F1 | Open Help |

## Run the portable Windows x64 build

Download the **Chiroprinter-1.0.0-Windows-x64** ZIP from [GitHub Releases](https://github.com/Ampleforth/Chiroprinter/releases). Extract the ZIP, then run **Chiroprinter.exe** inside the extracted folder. Keep the DLLs and subfolders beside it. Windows still needs the driver for your chosen printer.

## Build on Windows

Use Qt 6.8 or later for MSVC 2022, Visual Studio Build Tools, CMake, and Ninja. Run these from a Visual Studio developer prompt with Qt's `bin` directory on `PATH`.

```powershell
qt-cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
windeployqt --release --qmldir src build\chiroprinter.exe
```

Run `build\chiroprinter.exe`. For distribution, deploy into a clean folder and test on a Windows machine without a Qt development installation. Use the Windows printer driver's stock and margin settings. [Qt Windows deployment documentation](https://doc.qt.io/qt-6/windows-deployment.html)

## License

Chiroprinter is licensed under the GNU General Public License version 3. Read the full text in **Settings → About** or the repository’s `LICENSE` file. Portable Windows builds include the source for the packaged version. `THIRD-PARTY-NOTICES` preserves the MIT notices for the original scaffold.
