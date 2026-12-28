# Where %%check leaves the test results. In the build tree, unless the release
# build asks for a directory that outlives it.
%{!?test_evidence_dir:%global test_evidence_dir %{_builddir}/%{name}-%{version}}

Name:           signalsquirrel
Version:        1.4.0
Release:        1%{?dist}
Summary:        Wi-Fi site survey, heatmaps and 802.11k/v/r roaming diagnostics
License:        GPL-3.0-or-later
URL:            https://github.com/rene-timmermans/SignalSquirrel
# Deterministic source archive supplied by scripts/release.py.
Source0:        %{name}-%{version}.tar.gz

BuildRequires:  cmake
BuildRequires:  ninja-build
BuildRequires:  gcc-c++
BuildRequires:  extra-cmake-modules >= 6.11
BuildRequires:  cmake(Qt6Core) >= 6.8
BuildRequires:  cmake(Qt6Gui)
BuildRequires:  cmake(Qt6Widgets)
BuildRequires:  cmake(Qt6DBus)
BuildRequires:  cmake(Qt6Network)
BuildRequires:  cmake(Qt6Test)
BuildRequires:  cmake(KF6CoreAddons) >= 6.11
BuildRequires:  cmake(KF6I18n)
BuildRequires:  cmake(KF6XmlGui)
BuildRequires:  cmake(KF6ConfigWidgets)
BuildRequires:  cmake(KF6WidgetsAddons)
BuildRequires:  cmake(KF6IconThemes)
BuildRequires:  cmake(KF6Crash)
BuildRequires:  cmake(KF6NetworkManagerQt)
BuildRequires:  pkgconfig(libnl-3.0)
BuildRequires:  pkgconfig(libnl-genl-3.0)
BuildRequires:  pkgconfig(poppler-qt6)
BuildRequires:  desktop-file-utils
BuildRequires:  gettext
BuildRequires:  appstream

Requires:       NetworkManager
Requires:       hicolor-icon-theme
Requires:       shared-mime-info
Requires:       desktop-file-utils
Requires:       hwdata
Recommends:     breeze-icon-theme
Recommends:     plasma-breeze

%description
SignalSquirrel measures Wi-Fi coverage on a floor plan, renders heatmaps,
shows a channel graph with free channel advice and analyses 802.11k, 802.11v
and 802.11r roaming behaviour. Built with KDE Frameworks 6.

%prep
%autosetup

%build
%cmake -G Ninja -DBUILD_TESTING=ON
%cmake_build

%install
%cmake_install
%find_lang %{name}

%check
desktop-file-validate %{buildroot}%{_datadir}/applications/com.infodatek.signalsquirrel.desktop
appstreamcli validate --no-net %{buildroot}%{_metainfodir}/com.infodatek.signalsquirrel.metainfo.xml
export QT_QPA_PLATFORM=offscreen
%ctest --output-junit %{test_evidence_dir}/tests.xml
cp "%{__cmake_builddir}/Testing/Temporary/LastTest.log" %{test_evidence_dir}/tests.log

%files -f %{name}.lang
%license LICENSE
%doc README.md CHANGELOG.md
%{_bindir}/signalsquirrel
%{_datadir}/applications/com.infodatek.signalsquirrel.desktop
%{_metainfodir}/com.infodatek.signalsquirrel.metainfo.xml
%{_datadir}/mime/packages/com.infodatek.signalsquirrel.xml
%{_prefix}/lib/udev/rules.d/70-signalsquirrel-wispy.rules
%{_datadir}/icons/hicolor/*/apps/com.infodatek.signalsquirrel.png

%changelog
* Mon Dec 28 2026 René Timmermans <rene.timmermans@gmail.com> - 1.4.0-1
- Wi-Spy spectrum with density, looking back in time, utilization and signal shapes
* Wed Dec 23 2026 René Timmermans <rene.timmermans@gmail.com> - 1.3.0-1
- PDF files as floor plan; Spectrum page with channel load and Wi-Spy support
* Wed Dec 23 2026 René Timmermans <rene.timmermans@gmail.com> - 1.2.0-1
- Saved Time Graph stays apart from new scans; stricter checks on survey files and device scans
* Sun Dec 13 2026 René Timmermans <rene.timmermans@gmail.com> - 1.1.0-1
- Windows version with an installer for Windows 10 and 11
* Thu Dec 10 2026 René Timmermans <rene.timmermans@gmail.com> - 1.0.0-1
- First stable release: older surveys open and settings survive updates
- Speed test waits as long as a server asks after 429; warning after many Cloudflare tests
- Keyboard and screen reader support; Time Graph saved with a survey; speed test CSV export
* Mon Dec 07 2026 René Timmermans <rene.timmermans@gmail.com> - 0.5.1-1
- Speed test hardened against broken servers; time graph bounded; no scans during a speed test
* Mon Dec 07 2026 René Timmermans <rene.timmermans@gmail.com> - 0.5.0-1
- Time graph, channel rating and speed test; measurements use a scan started after the click
* Fri Dec 04 2026 René Timmermans <rene.timmermans@gmail.com> - 0.4.3-1
- Second code review: roam detection, security parsing, adapter changes, heatmap counting, time zones
* Fri Dec 04 2026 René Timmermans <rene.timmermans@gmail.com> - 0.4.2-1
- Fixes from a code review: CSV export, SSID handling, survey limits, EHT channel width
* Wed Dec 02 2026 René Timmermans <rene.timmermans@gmail.com> - 0.4.1-1
- Native platform compatibility checks and installed-package validation
* Wed Dec 02 2026 René Timmermans <rene.timmermans@gmail.com> - 0.4.0-1
- Analysis and Devices tabs
* Wed Dec 02 2026 René Timmermans <rene.timmermans@gmail.com> - 0.3.1-1
- Starts on the Networks tab, panels survive a restart, What's This removed
* Wed Dec 02 2026 René Timmermans <rene.timmermans@gmail.com> - 0.3.0-1
- Dutch translation, language choice and built-in handbook
* Wed Dec 02 2026 René Timmermans <rene.timmermans@gmail.com> - 0.2.1-1
- Application icon, MIME type for .ssq files
* Tue Dec 01 2026 René Timmermans <rene.timmermans@gmail.com> - 0.2.0-1
- First packaged release, see CHANGELOG.md
