pragma Singleton
import QtQuick

QtObject {
    id: apple

    property bool dark: false
    property int logFontSize: 12

    readonly property string fontSans: "Segoe UI Variable Text"
    readonly property string fontDisplay: "Segoe UI Variable Display"
    readonly property string fontMono: "Consolas"

    readonly property int controlHeight: 26
    readonly property int toolbarHeight: 32
    readonly property int pageMargin: 5
    readonly property int sectionGap: 4
    readonly property int cardPadding: 6
    readonly property int radiusSm: 5
    readonly property int radiusMd: 8
    readonly property int radiusLg: 10

    // Apple.com / macOS Surface Hierarchy
    readonly property color windowBg: dark ? "#000000" : "#F5F5F7"
    readonly property color sidebarBg: dark ? "#141416" : "#FBFBFD"
    readonly property color headerBg: dark ? "#141416" : "#FFFFFF"
    readonly property color cardBg: dark ? "#1C1C1E" : "#FFFFFF"
    readonly property color surfaceSubtle: dark ? "#2C2C2E" : "#F5F5F7"
    readonly property color surfaceHover: dark ? "#3A3A3C" : "#EBEBF0"
    readonly property color surfaceDown: dark ? "#48484A" : "#E0E0E6"
    readonly property color inputBg: dark ? "#242426" : "#F5F5F7"
    readonly property color inputFocusBg: dark ? "#1C1C1E" : "#FFFFFF"
    readonly property color logBg: dark ? "#111113" : "#FAFAFC"

    // Hairlines & Borders
    readonly property color hairline: dark ? "#2C2C2E" : "#E5E5EA"
    readonly property color border: dark ? "#38383A" : "#D2D2D7"

    // Typography Inks
    readonly property color textPrimary: dark ? "#F5F5F7" : "#1D1D1F"
    readonly property color textSecondary: dark ? "#A1A1A6" : "#6E6E73"
    readonly property color textTertiary: dark ? "#6E6E73" : "#86868B"

    // Apple Accent & Semantic Colors
    readonly property color accent: dark ? "#2997FF" : "#0071E3"
    readonly property color accentHover: dark ? "#40A6FF" : "#0077ED"
    readonly property color accentDown: dark ? "#0A84FF" : "#0066CC"
    readonly property color accentTint: dark ? "#102A45" : "#E8F3FF"
    readonly property color accentOnFill: "#FFFFFF"

    readonly property color success: dark ? "#30D158" : "#248A3D"
    readonly property color successTint: dark ? "#12331D" : "#E9F8ED"
    readonly property color danger: dark ? "#FF453A" : "#D70015"
    readonly property color dangerHover: dark ? "#FF6961" : "#B80012"
    readonly property color dangerTint: dark ? "#3B1516" : "#FFEBEA"
    readonly property color warning: dark ? "#FF9F0A" : "#B25000"
    readonly property color warningTint: dark ? "#38260E" : "#FFF4E5"
    readonly property color purple: dark ? "#BF5AF2" : "#8944AB"
    readonly property color purpleTint: dark ? "#2D1938" : "#F5ECFA"

    readonly property color searchHitBg: dark ? "#3B3115" : "#FFF8C5"
    readonly property color searchCurrentBg: dark ? "#1B4A8B" : "#CCE5FF"
    readonly property color logSelectionBg: dark ? "#1E4B7A" : "#B8DAFF"
}
