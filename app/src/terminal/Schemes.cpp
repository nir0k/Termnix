#include "terminal/Schemes.h"

#include <algorithm>
#include <vector>

namespace terminal {

namespace {

/// Builds a scheme from hexadecimal colour values.
Scheme make(const char *id, const char *name, const char *bg, const char *fg, const char *cursor,
            const std::array<const char *, 16> &ansi)
{
    Scheme s;
    s.id = QString::fromLatin1(id);
    s.name = QString::fromLatin1(name);
    s.background = QColor::fromString(QLatin1StringView(bg));
    s.foreground = QColor::fromString(QLatin1StringView(fg));
    s.cursor = QColor::fromString(QLatin1StringView(cursor));
    for (std::size_t i = 0; i < ansi.size(); ++i) {
        s.ansi[i] = QColor::fromString(QLatin1StringView(ansi[i]));
    }
    return s;
}

/// Returns the built-in schemes in their order. The colours are those the schemes publish:
/// GitHub Primer, Solarized, Dracula, Nord, Gruvbox, One Dark and Light and Catppuccin under MIT,
/// Monokai as plain colour values.
const std::vector<Scheme> &all()
{
    // clang-format off
    static const std::vector<Scheme> schemes{
        make("github-dark", "GitHub Dark", "#0d1117", "#e6edf3", "#2f81f7",
             {"#484f58", "#ff7b72", "#3fb950", "#d29922", "#58a6ff", "#bc8cff", "#39c5cf", "#b1bac4",
              "#6e7681", "#ffa198", "#56d364", "#e3b341", "#79c0ff", "#d2a8ff", "#56d4dd", "#f0f6fc"}),
        make("github-light", "GitHub Light", "#ffffff", "#1f2328", "#0969da",
             {"#24292f", "#cf222e", "#116329", "#4d2d00", "#0969da", "#8250df", "#1b7c83", "#6e7781",
              "#57606a", "#a40e26", "#1a7f37", "#633c01", "#218bff", "#a475f9", "#3192aa", "#8c959f"}),
        make("solarized-dark", "Solarized Dark", "#002b36", "#839496", "#93a1a1",
             {"#073642", "#dc322f", "#859900", "#b58900", "#268bd2", "#d33682", "#2aa198", "#eee8d5",
              "#002b36", "#cb4b16", "#586e75", "#657b83", "#839496", "#6c71c4", "#93a1a1", "#fdf6e3"}),
        make("solarized-light", "Solarized Light", "#fdf6e3", "#657b83", "#586e75",
             {"#073642", "#dc322f", "#859900", "#b58900", "#268bd2", "#d33682", "#2aa198", "#eee8d5",
              "#002b36", "#cb4b16", "#586e75", "#657b83", "#839496", "#6c71c4", "#93a1a1", "#fdf6e3"}),
        make("dracula", "Dracula", "#282a36", "#f8f8f2", "#f8f8f2",
             {"#21222c", "#ff5555", "#50fa7b", "#f1fa8c", "#bd93f9", "#ff79c6", "#8be9fd", "#f8f8f2",
              "#6272a4", "#ff6e6e", "#69ff94", "#ffffa5", "#d6acff", "#ff92df", "#a4ffff", "#ffffff"}),
        make("nord", "Nord", "#2e3440", "#d8dee9", "#d8dee9",
             {"#3b4252", "#bf616a", "#a3be8c", "#ebcb8b", "#81a1c1", "#b48ead", "#88c0d0", "#e5e9f0",
              "#4c566a", "#bf616a", "#a3be8c", "#ebcb8b", "#81a1c1", "#b48ead", "#8fbcbb", "#eceff4"}),
        make("gruvbox-dark", "Gruvbox Dark", "#282828", "#ebdbb2", "#ebdbb2",
             {"#282828", "#cc241d", "#98971a", "#d79921", "#458588", "#b16286", "#689d6a", "#a89984",
              "#928374", "#fb4934", "#b8bb26", "#fabd2f", "#83a598", "#d3869b", "#8ec07c", "#ebdbb2"}),
        make("one-dark", "One Dark", "#282c34", "#abb2bf", "#528bff",
             {"#282c34", "#e06c75", "#98c379", "#e5c07b", "#61afef", "#c678dd", "#56b6c2", "#abb2bf",
              "#5c6370", "#e06c75", "#98c379", "#e5c07b", "#61afef", "#c678dd", "#56b6c2", "#ffffff"}),
        make("monokai", "Monokai", "#272822", "#f8f8f2", "#f8f8f0",
             {"#272822", "#f92672", "#a6e22e", "#f4bf75", "#66d9ef", "#ae81ff", "#a1efe4", "#f8f8f2",
              "#75715e", "#f92672", "#a6e22e", "#f4bf75", "#66d9ef", "#ae81ff", "#a1efe4", "#f9f8f5"}),
        make("gruvbox-light", "Gruvbox Light", "#fbf1c7", "#3c3836", "#3c3836",
             {"#fbf1c7", "#cc241d", "#98971a", "#d79921", "#458588", "#b16286", "#689d6a", "#7c6f64",
              "#928374", "#9d0006", "#79740e", "#b57614", "#076678", "#8f3f71", "#427b58", "#3c3836"}),
        make("one-light", "One Light", "#fafafa", "#383a42", "#526fff",
             {"#383a42", "#e45649", "#50a14f", "#c18401", "#4078f2", "#a626a4", "#0184bc", "#a0a1a7",
              "#696c77", "#e45649", "#50a14f", "#c18401", "#4078f2", "#a626a4", "#0184bc", "#fafafa"}),
        make("catppuccin-latte", "Catppuccin Latte", "#eff1f5", "#4c4f69", "#dc8a78",
             {"#5c5f77", "#d20f39", "#40a02b", "#df8e1d", "#1e66f5", "#ea76cb", "#179299", "#acb0be",
              "#6c6f85", "#de293e", "#49af3d", "#eea02d", "#456eff", "#fe85d8", "#2d9fa8", "#bcc0cc"}),
    };
    // clang-format on
    return schemes;
}

/// The person's own schemes.
QList<Scheme> &own()
{
    static QList<Scheme> schemes;
    return schemes;
}

} // namespace

QStringList schemeIds()
{
    QStringList ids;
    for (const Scheme &s : all()) {
        ids.append(s.id);
    }
    for (const Scheme &s : own()) {
        ids.append(s.id);
    }
    return ids;
}

bool schemeExists(const QString &id)
{
    return schemeIds().contains(id);
}

bool isBuiltInScheme(const QString &id)
{
    return std::ranges::any_of(all(), [&id](const Scheme &s) { return s.id == id; });
}

void setOwnSchemes(const QList<Scheme> &schemes)
{
    own() = schemes;
}

Scheme scheme(const QString &id)
{
    for (const Scheme &s : all()) {
        if (s.id == id) {
            return s;
        }
    }
    for (const Scheme &s : own()) {
        if (s.id == id) {
            return s;
        }
    }
    return defaultScheme();
}

Scheme defaultScheme()
{
    return all().front();
}

} // namespace terminal
