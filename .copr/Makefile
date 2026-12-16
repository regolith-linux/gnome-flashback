# Same recipe as the generated .copr/Makefile of the other Regolith repositories (srpm for COPR's make_srpm, plus the
# Packit targets), written by hand for gnome-flashback: the spec lives in fedora/, its Version carries the upstream
# snapshot macros, and the gvc submodule is fetched before packing.
# COPR SCM "make_srpm": make -f .copr/Makefile srpm outdir=<dir> [spec=<spec>]
# Packit (.packit.yaml): make -s -f .copr/Makefile version | packit-archive | packit-spec
# Version and Release come from the spec. A commit tagged fedora/v* (testing/stable) keeps the spec's release; any
# other commit gets a snapshot release (<release>.<commit date>.<time>git<sha>) so every build upgrades. The v* tags
# of the Debian releases do not count here: the release in the spec is already older than their snapshots.
spec ?= fedora/gnome-flashback.spec
outdir ?= $(CURDIR)/_srpm

# sets $$name $$ver $$rel
vr = name=$$(rpmspec -q --srpm --qf '%{name}' $(spec)); ver=$$(rpmspec -q --srpm --qf '%{version}' $(spec)); \
  rel=$$(sed -n 's/^Release:[[:space:]]*\([^%]*\).*/\1/p' $(spec)); \
  git describe --exact-match --tags --match 'fedora/v*' >/dev/null 2>&1 || \
    rel=$$rel.$$(TZ=UTC git log -1 --format=%cd --date=format-local:%Y%m%d.%H%M%S)git$$(git rev-parse --short=7 HEAD)
setrel = sed -e "s/^Release:.*/Release:        $$rel%{?dist}/"

.PHONY: srpm prep tarball version packit-archive packit-spec

prep:
	@command -v rpmbuild >/dev/null && command -v git >/dev/null || dnf -y install rpm-build git-core tar gzip
	@git config --global --add safe.directory '*'
	@test -f gvc/gvc/gvc-mixer-control.c || git submodule update --init --recursive >&2

tarball: prep
	@mkdir -p $(outdir)
	@set -e; $(vr); \
	tar --exclude=.git --exclude=./_srpm --exclude=./_fedora_build --exclude=./_fedora_stage --exclude=./.fedora-patched \
	    --exclude=./target --transform "s|^\.|$$name-$$ver|" -czf $(outdir)/$$name-$$ver.tar.gz .

srpm: tarball
	set -e; $(vr); $(setrel) $(spec) > $(outdir)/$$name.spec; \
	rpmbuild -bs --define "_sourcedir $(outdir)" --define "_srcrpmdir $(outdir)" $(outdir)/$$name.spec

version:
	@$(vr); echo $$ver

# Packit create-archive: packed in _srpm (excluded from the tarball), then moved next to the spec; the last
# line printed is its path
packit-archive:
	@$(MAKE) -s -f .copr/Makefile tarball outdir=$(CURDIR)/_srpm >&2
	@$(vr); mv "_srpm/$$name-$$ver.tar.gz" $(dir $(spec)) && echo "$(dir $(spec))$$name-$$ver.tar.gz"

# Packit fix-spec-file: only the Release changes (Version keeps its snapshot macros)
packit-spec:
	@$(vr); $(setrel) -i $(spec)
