# Built with scripts/dev.sh rpm, which leaves the sources in place, and checked with scripts/rpmtest.sh

# The commits of .devcontainer/Containerfile. The first mpv whose library draws with gpu-next is not out yet,
# and it needs a newer libplacebo than that of Fedora: both are built here and kept apart from the system's.
%global mpv_version 0.42.0^%{?mpv_commit}%{!?mpv_commit:git}
%global libplacebo_version %{?libplacebo_commit}%{!?libplacebo_commit:git}
%global private %{_libdir}/%{name}
%global __provides_exclude_from ^%{private}/.*$
%global __requires_exclude ^(libmpv|libplacebo)\\.so.*$

Name:           mediaplayer
Version:        0.1.0
Release:        1%{?dist}
Summary:        Video player for Plasma that tells whether what is seen is faithful

# The player; mpv; libplacebo; the icons and nv-codec-headers; the rest, of the Rust crates.
License:        GPL-3.0-or-later AND GPL-2.0-or-later AND LGPL-2.1-or-later AND MIT AND (Apache-2.0 OR MIT)
Source0:        %{name}-%{version}.tar.gz
# cargo vendor
Source1:        %{name}-%{version}-crates.tar.gz
Source2:        mpv.tar.gz
Source3:        libplacebo.tar.gz
Source4:        nv-codec-headers.tar.gz

BuildRequires:  cargo
BuildRequires:  clang-devel
BuildRequires:  cmake >= 3.22
BuildRequires:  desktop-file-utils
BuildRequires:  extra-cmake-modules
BuildRequires:  gcc-c++
BuildRequires:  gettext
BuildRequires:  glslang-devel
BuildRequires:  libarchive-devel
BuildRequires:  make
BuildRequires:  meson
BuildRequires:  ninja-build
BuildRequires:  python3
BuildRequires:  rust
BuildRequires:  vulkan-headers
BuildRequires:  cmake(KF6CoreAddons)
BuildRequires:  cmake(KF6Crash)
BuildRequires:  cmake(KF6DBusAddons)
BuildRequires:  cmake(KF6I18n)
BuildRequires:  cmake(KF6IconThemes)
BuildRequires:  cmake(KF6Kirigami)
BuildRequires:  cmake(KF6WindowSystem)
BuildRequires:  cmake(Qt6Core)
BuildRequires:  cmake(Qt6DBus)
BuildRequires:  cmake(Qt6Quick)
BuildRequires:  qt6-qtbase-private-devel
BuildRequires:  pkgconfig(egl)
BuildRequires:  pkgconfig(gbm)
BuildRequires:  pkgconfig(lcms2)
BuildRequires:  pkgconfig(libass)
BuildRequires:  pkgconfig(libavcodec)
BuildRequires:  pkgconfig(libavdevice)
BuildRequires:  pkgconfig(libavfilter)
BuildRequires:  pkgconfig(libavformat)
BuildRequires:  pkgconfig(libdisplay-info)
BuildRequires:  pkgconfig(libdrm)
BuildRequires:  pkgconfig(libpipewire-0.3)
BuildRequires:  pkgconfig(libpulse)
BuildRequires:  pkgconfig(libva)
BuildRequires:  pkgconfig(luajit)
BuildRequires:  pkgconfig(shaderc)
BuildRequires:  pkgconfig(uchardet)
BuildRequires:  pkgconfig(vulkan)
BuildRequires:  pkgconfig(wayland-client)
BuildRequires:  pkgconfig(wayland-egl)
BuildRequires:  pkgconfig(wayland-protocols)
BuildRequires:  pkgconfig(xkbcommon)
BuildRequires:  pkgconfig(zimg)

Requires:       hicolor-icon-theme
Requires:       kf6-kirigami
Requires:       kf6-qqc2-desktop-style
# H.264 and HEVC, which the FFmpeg of Fedora does not have. It is in RPM Fusion and lives next to that of
# Fedora; without that repository the player gets installed all the same.
Recommends:     libavcodec-freeworld
# So that no other program is offered what is only for this one.
Provides:       bundled(mpv) = %{mpv_version}
Provides:       bundled(libplacebo) = %{libplacebo_version}

%description
Video player for KDE Plasma with mpv underneath. It shows HDR and wide colour as
they are when the screen can, says at a glance whether anything is lost between
the file and the screen, why, and what can be done about it, and has the
subtitles, the keys and the settings that a demanding viewer expects.

%prep
%setup -q -a 1 -a 2 -a 3 -a 4
mkdir -p .cargo
cat > .cargo/config.toml <<'EOF'
[source.crates-io]
replace-with = "vendored-sources"
[source.vendored-sources]
directory = "vendor"
EOF

%build
%set_build_flags
deps="${PWD}/deps"
# libplacebo has a header that leaves its path in whoever uses it.
export CFLAGS="${CFLAGS} -fmacro-prefix-map=${PWD}=." CXXFLAGS="${CXXFLAGS} -fmacro-prefix-map=${PWD}=."
make -C nv-codec-headers install PREFIX=/usr DESTDIR="${deps}"
use() { sed -i "s,^prefix=.*,prefix=${deps}/usr," "${deps}"/usr/lib/pkgconfig/*.pc; }
use
export PKG_CONFIG_PATH="${deps}/usr/lib/pkgconfig"
options=(--prefix=/usr --libdir=lib --buildtype=release --wrap-mode=nodownload)
meson setup libplacebo-build libplacebo "${options[@]}" \
  -Ddemos=false -Dtests=false -Dvulkan=enabled -Dopengl=enabled -Dlcms=enabled
DESTDIR="${deps}" meson install -C libplacebo-build
use
meson setup mpv-build mpv "${options[@]}" -Db_ndebug=false \
  -Dlibmpv=true -Dcplayer=false -Dgl=enabled -Degl-wayland=enabled -Dvulkan=enabled -Dwayland=enabled \
  -Dx11=disabled -Dcuda-hwaccel=enabled -Dcuda-interop=enabled -Dpipewire=enabled -Dmanpage-build=disabled
DESTDIR="${deps}" meson install -C mpv-build
use

export CARGO_HOME="${PWD}/.cargo" RUSTFLAGS="--remap-path-prefix=${PWD}=."
%cmake -G Ninja
%cmake_build

%install
%cmake_install
install -d %{buildroot}%{private}
cp -P deps/usr/lib/libmpv.so.* deps/usr/lib/libplacebo.so.* %{buildroot}%{private}/
licenses=%{buildroot}%{_datadir}/licenses/%{name}
install -m 644 mpv/LICENSE.GPL "${licenses}/mpv.txt"
install -m 644 libplacebo/LICENSE "${licenses}/libplacebo.txt"
CARGO_HOME="${PWD}/.cargo" packaging/crate-licenses.sh vendor > "${licenses}/rust-crates.txt"
%find_lang %{name}

%check
desktop-file-validate %{buildroot}%{_datadir}/applications/%{name}.desktop
export CARGO_HOME="${PWD}/.cargo" RUSTFLAGS="--remap-path-prefix=${PWD}=."
export PKG_CONFIG_PATH="${PWD}/deps/usr/lib/pkgconfig" LD_LIBRARY_PATH="${PWD}/deps/usr/lib"
cargo test --release --offline --locked --package engine --target-dir %{_vpath_builddir}/cargo

%files -f %{name}.lang
%{_bindir}/%{name}
%{private}
%{_datadir}/applications/%{name}.desktop
%{_datadir}/icons/hicolor/scalable/apps/%{name}.svg
%dir %{_datadir}/licenses/%{name}
%license %{_datadir}/licenses/%{name}/*

%changelog
* Thu Dec 24 2026 PlasmaCenter - 0.1.0-1
- First package
