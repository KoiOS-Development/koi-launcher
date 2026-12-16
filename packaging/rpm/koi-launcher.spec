Name:           koi-launcher
Version:        0.1.0
Release:        1%{?dist}
Summary:        Keyboard-first launcher for Xfce

License:        GPL-3.0-or-later AND Unicode-3.0
URL:            https://github.com/KoiOS-Development/koi-launcher
Source0:        %{url}/archive/v%{version}/%{name}-%{version}.tar.gz

BuildRequires:  gcc
BuildRequires:  meson
BuildRequires:  pkgconfig(gio-unix-2.0)
BuildRequires:  pkgconfig(glib-2.0)
BuildRequires:  pkgconfig(gtk+-3.0)
BuildRequires:  pkgconfig(gdk-x11-3.0)
BuildRequires:  pkgconfig(gtk-layer-shell-0)
# For the tests
BuildRequires:  appstream
BuildRequires:  desktop-file-utils
BuildRequires:  man-db
BuildRequires:  tzdata

Recommends:     xdotool
Recommends:     xfce4-session
Recommends:     xfce4-terminal
Recommends:     xfconf
Suggests:       picom

%description
Koi Launcher is one search field for apps, system commands, maths, links,
shell commands, web searches, clipboard history, files and notes, in the
spirit of Raycast. It replaces xfce4-appfinder in Koi OS.

It finds apps by name, word or initials and puts the ones used most first;
calculates, converts units and does date maths as you type; locks the
screen, logs out, suspends, restarts and shuts down; keeps a searchable
clipboard history of text, images, files, links and colors; searches
files, keeps quick notes and opens saved links; and inserts emoji and
symbols. Any result can be bound to a global hotkey through Xfce's
keyboard settings.

It starts hidden at login, so it opens at once. On Wayland compositors
with layer-shell it runs as an overlay.

%prep
%autosetup

%build
%meson
%meson_build

%install
%meson_install

%check
%meson_test

%files
%license COPYING
%doc README.md
%{_bindir}/koi-launcher
%config(noreplace) %{_sysconfdir}/xdg/autostart/org.koi.Launcher.autostart.desktop
%{_datadir}/applications/org.koi.Launcher.desktop
%{_datadir}/icons/hicolor/scalable/apps/org.koi.Launcher.svg
%{_datadir}/icons/hicolor/scalable/apps/org.koi.Launcher-light.svg
%{_datadir}/metainfo/org.koi.Launcher.metainfo.xml
%{_mandir}/man1/koi-launcher.1*

%changelog
* Thu Dec 17 2026 Fahim Abrar Saikat <fahimabrar.saikat@gmail.com> - 0.1.0-1
- Initial release
- One search field for apps, system commands, maths, unit and date
  conversions, links, shell commands, web searches, clipboard history,
  files and notes, with the most used items first
- Aliases and global hotkeys for any item, through Xfce's keyboard settings
- Starts hidden at login; --run runs an item from a hotkey, --version
  prints the version
- Follows the GTK theme, with a frosted look under koi-compositor and a
  layer-shell overlay on Wayland
- Man page and AppStream metadata
