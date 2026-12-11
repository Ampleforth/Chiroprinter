#include "appearance.h"
#include <QColor>
#include <cmath>

namespace {

double luminance(const QColor &color) {
    const auto linear = [](double c) { return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4); };
    return 0.2126 * linear(color.redF()) + 0.7152 * linear(color.greenF()) + 0.0722 * linear(color.blueF());
}

double contrast(const QColor &a, const QColor &b) {
    const auto x = luminance(a), y = luminance(b);
    return (qMax(x, y) + 0.05) / (qMin(x, y) + 0.05);
}

QColor readable(QColor color, const QList<QColor> &surfaces, bool light, double minimum) {
    const auto original = color;
    const double target = light ? 0.0 : 1.0;
    for (int i = 0; i <= 100; ++i) {
        bool passes = true;
        for (const auto &surface : surfaces)
            passes = passes && contrast(color, surface) >= minimum;
        if (passes)
            return color;
        const double mix = (i + 1) / 100.0;
        if (i < 100)
            color = QColor::fromRgbF(original.redF() * (1 - mix) + target * mix,
                                    original.greenF() * (1 - mix) + target * mix,
                                    original.blueF() * (1 - mix) + target * mix);
    }
    return color;
}

QVariantMap theme(const QString &id, const QString &name, bool light,
                  const QString &background, const QString &surface, const QString &header,
                  const QString &grid, const QString &text, const QString &secondary,
                  const QString &accent, const QString &edit, const QString &copy, const QString &remove) {
    const QList<QColor> surfaces{QColor(background), QColor(surface), QColor(header), QColor(grid)};
    const auto textColor = [&](const QString &value) { return readable(QColor(value), surfaces, light, 4.5); };
    const QColor selected = textColor(accent);
    const auto selectionText = contrast(Qt::black, selected) >= contrast(Qt::white, selected) ? Qt::black : Qt::white;
    return {{"id", id}, {"name", name}, {"light", light}, {"background", background}, {"surface", surface},
            {"header", header}, {"grid", grid}, {"text", textColor(text)}, {"secondary", textColor(secondary)},
            {"accent", selected}, {"highlightText", QColor(selectionText)},
            {"ruleOperator", readable(QColor(accent), {QColor(background), QColor(surface)}, light, 7.1)},
            {"outline", readable(QColor(grid), surfaces, light, 3.0)},
            {"edit", textColor(edit)}, {"copy", textColor(copy)}, {"remove", textColor(remove)}};
}

}

const QVariantList &appThemes() {
    static const QVariantList themes{
        theme("dracula", "Dracula", false, "#282a36", "#21222c", "#303241", "#44475a",
              "#f8f8f2", "#c7c8d4", "#bd93f9", "#f1fa8c", "#8be9fd", "#ff5555"),
        theme("catppuccin-latte", "Catppuccin Latte", true, "#eff1f5", "#e6e9ef", "#dce0e8", "#acb0be",
              "#4c4f69", "#5c5f77", "#8839ef", "#a46100", "#116b80", "#d20f39"),
        theme("catppuccin-frappe", "Catppuccin Frappé", false, "#303446", "#292c3c", "#414559", "#626880",
              "#c6d0f5", "#b5bfe2", "#ca9ee6", "#e5c890", "#85c1dc", "#e78284"),
        theme("catppuccin-macchiato", "Catppuccin Macchiato", false, "#24273a", "#1e2030", "#363a4f", "#5b6078",
              "#cad3f5", "#b8c0e0", "#c6a0f6", "#eed49f", "#7dc4e4", "#ed8796"),
        theme("catppuccin-mocha", "Catppuccin Mocha", false, "#1e1e2e", "#181825", "#313244", "#585b70",
              "#cdd6f4", "#bac2de", "#cba6f7", "#f9e2af", "#74c7ec", "#f38ba8"),
        theme("nord", "Nord", false, "#2e3440", "#272c36", "#3b4252", "#4c566a",
              "#eceff4", "#d8dee9", "#88c0d0", "#ebcb8b", "#8fbcbb", "#e88993"),
        theme("solarized-light", "Solarized Light", true, "#fdf6e3", "#eee8d5", "#e4ddc8", "#aeb5a5",
              "#073642", "#586e75", "#5b55a7", "#946600", "#176e66", "#b82b24")
    };
    return themes;
}
