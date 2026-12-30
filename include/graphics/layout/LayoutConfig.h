#pragma once

// Which layout back-ends this build carries. An EEZ export is only compiled for its own VIEW_<WxH>.
#if defined(VIEW_480x222)
#define MUI_EEZ_LAYOUT 1
#endif
#if defined(VIEW_LARGE)
#define MUI_XML_LAYOUT 1
#endif
#if defined(MUI_EEZ_LAYOUT) || defined(MUI_XML_LAYOUT)
#define MUI_PLUGGABLE 1
#endif
