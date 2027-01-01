#include "graphics/layout/LayoutScale.h"

#include <doctest/doctest.h>

TEST_CASE("LayoutScale fits the 1024x600 design into smaller displays and never enlarges it")
{
    CHECK(layoutScale::permille(1024, 600) == 1000);
    CHECK(layoutScale::permille(1280, 800) == 1000);
    CHECK(layoutScale::permille(800, 480) == 781);  // width is the tighter side
    CHECK(layoutScale::permille(1024, 480) == 800); // height is
}

TEST_CASE("LayoutScale keeps scaled sizes visible")
{
    CHECK(layoutScale::apply(152, 781) == 118);
    CHECK(layoutScale::apply(-32, 781) == -24);
    CHECK(layoutScale::apply(1, 781) == 1);
    CHECK(layoutScale::apply(0, 781) == 0);
    CHECK(layoutScale::apply(32767, 781) == 32767); // LV_RADIUS_CIRCLE
}

TEST_CASE("LayoutScale rewrites only pixel attributes of a layout")
{
    const char *xml = "<lv_bar width=\"100\" height=\"content\" style_pad_all=\"#pad\" max_value=\"100\" flex_grow=\"2\"/>"
                      "<style name=\"card\" radius=\"20\" bg_opa=\"200\" pad_top=\"10\" grid_column_dsc_array=\"fr(11)\"/>"
                      "<lv_obj width=\"50%\" style_min_height=\"500\" y=\"-28\" text=\"100\"/>";
    CHECK(layoutScale::applyToXml(xml, 500) ==
          "<lv_bar width=\"50\" height=\"content\" style_pad_all=\"#pad\" max_value=\"100\" flex_grow=\"2\"/>"
          "<style name=\"card\" radius=\"10\" bg_opa=\"200\" pad_top=\"5\" grid_column_dsc_array=\"fr(11)\"/>"
          "<lv_obj width=\"50%\" style_min_height=\"250\" y=\"-14\" text=\"100\"/>");
}

TEST_CASE("LayoutScale scales the default of size props")
{
    const char *xml = "<prop name=\"title_width\" type=\"string\" default=\"92\"/><prop name=\"count\" default=\"92\"/>";
    CHECK(layoutScale::applyToXml(xml, 500) ==
          "<prop name=\"title_width\" type=\"string\" default=\"46\"/><prop name=\"count\" default=\"92\"/>");
}
