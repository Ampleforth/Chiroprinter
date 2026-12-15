# Chiroprinter

Chiroprinter prints book spine labels for library catalogers. Create multiple templates per branch and fill label fields automatically from the Koha API. Limited SIP2 lookup is also available.

Scan a batch of barcodes, select a matching template per book, edit the previews, and print the whole batch in one job. The examples below use fictional branches and catalog records for George Orwell’s *1984*, Ray Bradbury’s *Fahrenheit 451*, and Lois Lowry’s *The Giver*.

![Scan queue showing 1984, Fahrenheit 451, and The Giver with branch-specific template dropdowns](docs/screenshots/scan-and-templates.png)

## Install

**Windows x64.** Download `Chiroprinter-1.0.1-Windows-x64.zip` from [GitHub Releases](https://github.com/Ampleforth/Chiroprinter/releases). Extract the ZIP and open `Chiroprinter.exe`. Keep the DLLs and folders beside the executable. Install the driver for your label printer separately.

**Linux and Omarchy.** Install CMake, a C++17 compiler, Qt 6 Base, Qt Declarative, and Qt SVG, then run the following from the repository root.

```sh
bin/test
./build/chiroprinter
```

To install Chiroprinter and its book-spine icon in the application launcher, run `cmake --install build --prefix ~/.local`.

## Set up Koha and your printer

1. **Connect to Koha.** Enable `RESTOAuth2ClientCredentials` in Koha. Create an API key for a cataloging account with the `catalogue` permission. In **Settings → Koha API**, enter the staff HTTPS URL, client ID, and secret. All branches use this connection. Windows stores the secret in Credential Manager. Linux uses Secret Service via `secret-tool`, which is part of `libsecret` on Arch.
2. **Add branches.** Under **Branches**, use the exact short library code that Koha returns as the item's **Home Library**. The app uses that code to choose which branch’s templates to offer. The pencil renames a branch. The trash icon removes a branch and its templates after confirmation.
3. **Set up printing.** Under **Settings → Print settings**, choose the preferred printer, the units, and the starting dimensions for new templates. The default is **1.25 in wide × 1 in tall**. Switching between inches and millimeters preserves the physical size. Edit an existing template to change its dimensions.

Koha API lookup uses the item barcode and the linked bibliographic record. If a server lacks the OAuth2 client-credentials grant, check its Koha preference and OAuth2 server module. For a rejected key, verify the client ID and secret and confirm the staff API is reachable. **SIP settings** in the Koha API tab let you use SIP2 on older deployments. An existing SIP setup remains active until you save API settings. [Koha REST API reference](https://api.koha-community.org/) · [Koha SIP2 manual](https://koha-community.org/manual/latest/en/html/apis_protocols.html#sip2)

## Create branch templates

Open **Templates**, select a branch, and choose **New template**. Branches and templates are listed alphabetically. You can search templates by name. Click a template name or any of its matching rules to see a sample label and its color-coded line legend. Use the pencil to edit, the copy icon to clone to another branch, and the trash icon to delete.

![Fictional branch templates showing matching rules and a sample label for 1984](docs/screenshots/templates.png)

- **Build the label.** Each entry can use fixed text, a Koha field, or a custom field key. Set its font, point size, weight, capitalization, and optional prefix or suffix. Trim a field by character count or by a numbered delimiter occurrence. Select **Same line as above** to put an entry beside the one above it with a space between them. **Split words** puts each word on its own line. The app wraps at word boundaries first and tries hyphenation if the label would overflow.
- **Choose the source fields.** Common choices include call number, title, author, author cutter, collection, item type, shelving location, series, volume, year, copy, and Accelerated Reader data from MARC 526. Custom keys such as `ITEM.inventory_number` and `MARC.521.a` let you use additional values when Koha supplies them.
- **Set the matching rules.** Choose Item Type, Shelving Location, Collection Code, or a custom field. Enter the code used by that branch. **Match any (OR)** admits an item when at least one rule matches. **Match all (AND)** requires every rule. A template with no rules is offered for every item in its branch.
- **Check the preview.** The builder and preview use your theme’s colors to identify each field. When you move a field, its color moves with it. Printed text stays black. The app lists Arial Rounded MT Bold, Calibri, and Tahoma. Install the fonts you intend to print with. The preview flags substitutions and text that exceeds the label.

![Template builder with color-coded call number and title fields for 1984](docs/screenshots/template-builder.png)

**Settings → Skipped title words** controls the **First word of title** field. The default list includes *a*, *an*, *of*, and *the*. Enter one word per line or separate words with commas. Matching ignores capitalization. An empty list uses the first word as it appears in the title.

## Scan, review, and print

1. Set your scanner to act as a keyboard and send Enter after each barcode. **Auto-Query** looks up each scan as it arrives. To make a batch query, turn it off, scan your items, and choose **Submit to Koha**.
2. Review the title, author, Home Library, item type, and shelving location when available. Choose a template for each item. Use the trash icon to remove an item from the batch.
3. Select **Review labels** to see the labels at their actual aspect ratio. Make final text edits in the review pane or fill in fields Koha left blank. Those edits apply to the current batch.
4. Select **Print batch** to send one label per page in scan order. Windows prints directly to the preferred printer or the system default. Enable **Show Windows print dialog** under **Settings → Print settings** if you want to choose the printer or stock for each job.

![Editable label previews for 1984, Fahrenheit 451, and The Giver](docs/screenshots/review-labels.png)

**Use printer margins** is on by default in **Settings → Print settings**. The printer sets the margins and label feed. Previews show the template before the printer’s margins are applied. On Windows, labels start 1/8 inch from the left printable edge and 3/32 inch from the top printable edge. Turning **Use printer margins** off adds a 1/16-inch top inset and ensures 1/8-inch side insets. If the selected Windows printer's form is smaller than the labels, Chiroprinter requests the needed stock size for that job. The driver controls which sizes it accepts and may clip text outside its printable area.

| Shortcut | Action |
| --- | --- |
| Enter | Add the barcode |
| Ctrl+L | Focus the barcode field |
| Ctrl+P | Print from the review screen |
| Ctrl+Q | Quit |
| F1 | Open the in-app walkthrough |

## Share configuration

Under **Settings → Share configuration**, export the branches you want to share as a JSON file. The export includes those branches, their templates, and the skipped title words. Credentials, Koha endpoints, and printer settings stay on the workstation.

On the receiving workstation, import the file and review new or changed templates. Unchanged duplicates are skipped automatically. New templates default to **Import** and changed templates with one matching name default to **Overwrite**. Compare the two sample labels before deciding whether to overwrite, rename, or skip a duplicate. To replace the local skipped-word list, select **Import skipped title words** when the incoming list differs.

## Appearance, About, and updates

Editable text boxes in Settings have the same outlines as template fields. The outline thickens and changes color when a field has focus.

In **Settings → Appearance**, select a thumbnail to apply and save a theme immediately. A checkmark identifies the current theme. Dracula is the default. Light themes include Catppuccin Latte, Solarized Light, Porcelain, Sage, and Rosewater. **Settings → About** shows the app version and the full GPLv3 license. It also has a **Check for updates** button. On launch, the app checks the latest public GitHub release and offers a link if its version is newer. The **More Info** link at the bottom opens the project on GitHub.

## Build on Windows

Use Qt 6.8 or later for MSVC 2022, Visual Studio C++ Build Tools, and CMake. Open a Visual Studio developer prompt with Qt’s `bin` directory on `PATH`.

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
./bin/package-windows.ps1
```

The packaging script bundles the Qt runtime, verifies that the executable is x64, and smoke-tests the portable app. Use a fresh output directory for each build.

## License

Chiroprinter is licensed under the GNU General Public License version 3. See [LICENSE](LICENSE) and [THIRD-PARTY-NOTICES](THIRD-PARTY-NOTICES). The **Source code** downloads on each release page provide the corresponding Chiroprinter source alongside the portable Windows ZIP.
