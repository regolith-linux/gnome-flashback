# Regolith fork of gnome-flashback, based on Fedora's gnome-flashback.spec
# (https://src.fedoraproject.org/rpms/gnome-flashback, f44/f45/rawhide: 3.58.0).
# Built from this git tree by .copr/Makefile (COPR make_srpm), not from a release tarball.

# Build with Compiz session
# * Disable due minimum 'libcompizconfig' >= 0.9.14.0 version
%bcond_with compiz_session

%global snapdate 20261130
%global snapcommit 10aadf7

Name:           gnome-flashback
# Upstream master snapshot (3.58.0 + 23 commits) with Regolith's open upstream MRs merged in
Version:        3.58.0^%{snapdate}git%{snapcommit}
Release:        1.regolith2%{?dist}
Summary:        GNOME Flashback session

License:        GPL-3.0-or-later
URL:            https://github.com/regolith-linux/gnome-flashback
Source0:        %{name}-%{version}.tar.gz

BuildRequires:  autoconf
BuildRequires:  autoconf-archive
BuildRequires:  automake
BuildRequires:  desktop-file-utils
BuildRequires:  gcc
BuildRequires:  gettext-devel
BuildRequires:  gnome-common
BuildRequires:  intltool
BuildRequires:  libtool
BuildRequires:  make
BuildRequires:  systemd-rpm-macros

# !75 (Night Light)
BuildRequires:  pkgconfig(colord) >= 1.4.5
BuildRequires:  pkgconfig(gdk-pixbuf-2.0) >= 2.32.2
BuildRequires:  pkgconfig(gdm)
BuildRequires:  pkgconfig(glib-2.0) >= 2.82.0
%ifnarch s390x
BuildRequires:  pkgconfig(gnome-bluetooth-3.0)
%endif
BuildRequires:  pkgconfig(gnome-desktop-3.0) >= 43
BuildRequires:  pkgconfig(gsettings-desktop-schemas) >= 42.0
BuildRequires:  pkgconfig(gtk+-3.0) >= 3.22.0
# upstream master (org.gnome.Shell.Brightness)
BuildRequires:  pkgconfig(gudev-1.0)
BuildRequires:  pkgconfig(ibus-1.0) >= 1.5.2
BuildRequires:  pkgconfig(libcanberra-gtk3) >= 0.13
BuildRequires:  pkgconfig(libgnome-panel) >= 3.49
BuildRequires:  pkgconfig(libpulse-mainloop-glib)
BuildRequires:  pkgconfig(libpulse)
BuildRequires:  pkgconfig(pango)
BuildRequires:  pkgconfig(polkit-agent-1) >= 0.97
BuildRequires:  pkgconfig(polkit-gobject-1) >= 0.97
BuildRequires:  pkgconfig(systemd)
BuildRequires:  pkgconfig(upower-glib) >= 0.99.0
BuildRequires:  pkgconfig(x11-xcb)
BuildRequires:  pkgconfig(x11)
BuildRequires:  pkgconfig(xcb-randr)
BuildRequires:  pkgconfig(xext)
BuildRequires:  pkgconfig(xfixes)
BuildRequires:  pkgconfig(xi) >= 1.6.0
BuildRequires:  pkgconfig(xtst)
BuildRequires:  pkgconfig(xkbfile)
BuildRequires:  pkgconfig(xkeyboard-config)
BuildRequires:  pkgconfig(xrandr) >= 1.5.0
BuildRequires:  pkgconfig(xxf86vm) >= 1.1.4
%if %{with compiz_session}
BuildRequires:  pkgconfig(compiz)
BuildRequires:  pkgconfig(libcompizconfig) >= 0.9.14.0
%endif

Requires:       gnome-applets%{?_isa}
Requires:       gnome-keyring%{?_isa}
Requires:       gnome-panel%{?_isa}
Requires:       gnome-session%{?_isa}
Requires:       gnome-settings-daemon%{?_isa}
Requires:       metacity%{?_isa}
Requires:       tecla%{?_isa}

Recommends:     alacarte
Recommends:     geoclue2%{?_isa}
Recommends:     nautilus%{?_isa}
Recommends:     network-manager-applet%{?_isa}
Recommends:     gnome-power-manager

%if %{with compiz_session}
Suggests:       compiz%{?_isa}
%endif

# https://fedoraproject.org/wiki/Changes/EncourageI686LeafRemoval
ExcludeArch:    %{ix86}

%description
GNOME Flashback is a session for GNOME 3 which was initially called "GNOME
Fallback", and shipped as a stand-alone session in Debian and Ubuntu. It
provides a similar user experience to the GNOME 2.x series sessions. The
differences to the MATE project is that GNOME Flashback uses GTK+ 3 and tries to
follow the current GNOME development by integrating recent changes of the GNOME
libraries. The development currently lags behind a little but a lot of progress
has been made and most importantly many open bugs have been fixed.

This is the Regolith build: upstream master with Regolith's pending upstream
merge requests merged in (see README.md).


%prep
%autosetup -p1 -n %{name}-%{version}
test -f gvc/gvc/gvc-mixer-control.c || { echo "gvc submodule missing from the source tarball"; exit 1; }
NOCONFIGURE=1 gnome-autogen.sh


%build
%if %{with compiz_session}
%configure --with-compiz-session
%else
%configure
%endif
%make_build


%install
%make_install
%find_lang %{name}

install -D -m 0644 fedora/%{name}.pamd %{buildroot}%{_sysconfdir}/pam.d/%{name}


%check
desktop-file-validate %{buildroot}%{_datadir}/applications/*.desktop


%post
%systemd_user_post %{name}.service

%preun
%systemd_user_preun %{name}.service


%files -f %{name}.lang
%license COPYING
%doc NEWS README.md
%config %{_sysconfdir}/pam.d/%{name}
%{_bindir}/%{name}
%{_datadir}/applications/%{name}.desktop
%{_datadir}/desktop-directories/*.directory
%{_datadir}/glib-2.0/schemas/*.gschema.override
%{_datadir}/glib-2.0/schemas/*.gschema.xml
%{_datadir}/glib-2.0/schemas/org.gnome.%{name}.desktop.enums.xml
%{_datadir}/gnome-control-center/keybindings/50-%{name}-screenshots.xml
%{_datadir}/gnome-panel/layouts/%{name}.layout
%{_datadir}/gnome-session/sessions/%{name}-metacity.session
%{_datadir}/xsessions/%{name}-metacity.desktop
%{_libdir}/gnome-panel/modules/system_indicators.so
%{_libexecdir}/%{name}-clipboard
%{_libexecdir}/%{name}-idle-monitor
%{_libexecdir}/%{name}-media-keys
%{_libexecdir}/%{name}-metacity
%{_libexecdir}/%{name}-polkit
%{_sysconfdir}/xdg/autostart/%{name}-geoclue-demo-agent.desktop
%{_sysconfdir}/xdg/autostart/%{name}-nm-applet.desktop
%{_sysconfdir}/xdg/menus/%{name}-applications.menu
%{_userunitdir}/*%{name}*

%if %{with compiz_session}
%{_datadir}/gnome-session/sessions/%{name}-compiz.session
%{_datadir}/xsessions/%{name}-compiz.desktop
%{_libexecdir}/%{name}-compiz
%endif


%changelog
* Mon Dec 07 2026 Regolith Linux <regolith.linux@gmail.com> - 3.58.0^20261130git10aadf7-1.regolith2
- PAM: load pam_gnome_keyring.so only if it is installed ("-auth"), as gdm's
  PAM files do; Fedora 45 ships oo7 and no longer has the module

* Sun Dec 06 2026 Regolith Linux <regolith.linux@gmail.com> - 3.58.0^20261130git10aadf7-1.regolith1
- Regolith fork: upstream master 10aadf7 (2026-11-30; has !79, !80, !83) with
  the open upstream MRs !74 !75 !76 !77 !78 !81 !82 !84 !85 !86 !87 !88 merged
- Based on Fedora's gnome-flashback.spec 3.58.0 (f44/f45/rawhide); BuildRequires
  colord (!75), gudev-1.0 (master), autotools (built from git, not a tarball)
- PAM file shipped in fedora/gnome-flashback.pamd
