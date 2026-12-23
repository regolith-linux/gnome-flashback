# Regolith fork

This is Regolith's fork of
[GNOME Flashback](https://gitlab.gnome.org/GNOME/gnome-flashback). Regolith's
X11 session runs i3 on top of gnome-flashback, and the fixes it needs are
upstream merge requests that have been waiting for review for weeks. Until
upstream merges them, Regolith builds gnome-flashback from this fork instead of
carrying distro patches. The fork carries no code of its own: branch `regolith`
is upstream `master` plus the merge requests below, each merged unchanged with
`git merge --no-ff`, plus the packaging (`debian/`, `fedora/`, `.copr/`) and
this section.

Base: upstream `master` at 10aadf7 (2026-11-30, 3.58.0 + 23 commits, with
[!79](https://gitlab.gnome.org/GNOME/gnome-flashback/-/merge_requests/79),
[!80](https://gitlab.gnome.org/GNOME/gnome-flashback/-/merge_requests/80) and
[!83](https://gitlab.gnome.org/GNOME/gnome-flashback/-/merge_requests/83)).
It builds against the GNOME stacks of Fedora 44, Fedora 45 and Ubuntu 26.04.

| MR | Change |
|---|---|
| [!74](https://gitlab.gnome.org/GNOME/gnome-flashback/-/merge_requests/74) | screensaver: keep the sleep inhibitor until the screen is locked |
| [!75](https://gitlab.gnome.org/GNOME/gnome-flashback/-/merge_requests/75) | backends: apply the Night Light color temperature |
| [!76](https://gitlab.gnome.org/GNOME/gnome-flashback/-/merge_requests/76) | input-settings: map tablets to their monitor, apply tablet, stylus and pad button settings |
| [!77](https://gitlab.gnome.org/GNOME/gnome-flashback/-/merge_requests/77) | screenshot: add InteractiveScreenshot and PickColor |
| [!78](https://gitlab.gnome.org/GNOME/gnome-flashback/-/merge_requests/78) | screensaver: allow accelerators on the lock screen |
| [!81](https://gitlab.gnome.org/GNOME/gnome-flashback/-/merge_requests/81) | screensaver: switch input sources on the lock screen |
| [!82](https://gitlab.gnome.org/GNOME/gnome-flashback/-/merge_requests/82) | shell: show monitor labels and OSDs on the right monitors, keep labels square |
| [!84](https://gitlab.gnome.org/GNOME/gnome-flashback/-/merge_requests/84) | monitor-manager: keep the current layout when a monitor is plugged in |
| [!85](https://gitlab.gnome.org/GNOME/gnome-flashback/-/merge_requests/85) | screensaver: use the login session gnome-flashback runs in |
| [!86](https://gitlab.gnome.org/GNOME/gnome-flashback/-/merge_requests/86) | keybindings: retry grabs that another client was holding |
| [!87](https://gitlab.gnome.org/GNOME/gnome-flashback/-/merge_requests/87) | monitor-config-manager: don't crash when a configured monitor is missing |
| [!88](https://gitlab.gnome.org/GNOME/gnome-flashback/-/merge_requests/88) | gpu-xrandr: probe the outputs on the first read |
| (not opened yet; branch `input-sources-mru-without-ibus`) | input-sources: save the MRU list when IBus isn't running |
| (not opened yet; commit e451732) | input-sources: keep the candidate popup on the monitor |
| (not opened yet; commit e402c66) | root-background: make a solid color root pixmap cover the screen |
| (not opened yet; branch `click-assist-locate-pointer`) | a11y-mouse: add click assist (simulated secondary click, hover click) and Locate Pointer |

All of them merge without conflicts. !84 and !87 change the same spot: the
result keeps !84's behaviour, and !87's NULL check runs first as a guard that
fails with the same error !84 would report a few lines later.

Packages: `debian/` is Ubuntu 26.04's packaging (3.58.0-6ubuntu1, same binary
packages) and builds as `3.58.0+git20261130.10aadf7+regolith1`; `fedora/` is
Fedora's spec and builds as `3.58.0^20261130git10aadf7-1.regolith1` through
`.copr/Makefile`. Both sort above the distro packages they replace.

## Going back to upstream

When upstream merges one of these MRs, merge upstream `master` into
`regolith` (`git merge upstream/master`) and remove the MR from the table
above. Because each MR was merged with its own commits unchanged, Git already
has those commits and nothing conflicts. If upstream rebased or changed an MR
before merging it, the commits differ: resolve any conflict in favour of
upstream's version (`git checkout --theirs` for the affected files, or redo the
merge from upstream). Bump the versions in `debian/changelog` and
`fedora/gnome-flashback.spec` after each sync. When upstream has merged all of
them, or makes a release that contains them, stop building this fork and go
back to the distro packages or upstream's release.

# About

GNOME Flashback is the backend of the GNOME Flashback desktop session. It 
provides the `gnome-flashback` and `gnome-flashback-clipboard` programs.
In addition, GNOME Flashback contains the `system-indicators` library.

## gnome-flashback

The `gnome-flashback` program contains a set of D-Bus backends that are used by
the GNOME Flashback desktop, they include the following:

* Accessibility Keyboard
* Audio Device Selection
* Automount Manager
* Desktop
* End Session Dialog
* Idle Monitor
* Input Settings
* Input Sources
* Notifications
* Policykit
* Root Background
* Screencast
* Screensaver
* Screenshot
* Shell
* Sound Applet
* Status Notifier Watcher

## Daemons

The `gnome-flashback-clipboard` is a daemon that provices clipboard
functionality.

## System Indicators

The `system-indicators` is a module that can be loaded by GNOME Panel
to display various system indicators such as:

* Bluetooth
* Desktop Menu Items
* Indicators
* Power
* Volume Settings

# Releases

You may download gnome-flashback releases and updates from the
[release server](https://download.gnome.org/sources/gnome-flashback/)

# Discussions

To discuss gnome-panel, you may use the
[discussion forum](https://discourse.gnome.org/).

# How to report bugs

Bugs should be reported in the issue section of
[GNOME Gitlab](https://gitlab.gnome.org/GNOME/gnome-flashback/issues)

You will need to create an account for yourself.

Please read the HACKING file for information on where to send changes or
bugfixes for this package.
