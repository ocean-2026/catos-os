/* driver.c -- semantic self-test for the lifted media_types module.
 * exit 42 when all assertions hold; 91..96 identify the failing check.
 * Our own test code; no upstream test content copied.
 */
#include <string.h>

int ce_main(int argc, char **argv)
{
    ns_media_answer a;
    const char *s;
    struct ns_node c1, c2, el;
    const char *r;

    (void)argc;
    (void)argv;

    /* 1: MP3 decoder stubbed off -> audio/mpeg cannot play. */
    a = ns_media_type_support("audio/mpeg", NS_MEDIA_ELEMENT_AUDIO,
                              NS_MEDIA_SOURCE_FILE);
    if (a != NS_MEDIA_CANNOT) return 91;

    /* 2: video/mpeg row with no codecs= parameter -> maybe. */
    a = ns_media_type_support("video/mpeg", NS_MEDIA_ELEMENT_VIDEO,
                              NS_MEDIA_SOURCE_FILE);
    if (a != NS_MEDIA_MAYBE) return 92;

    /* 3: listed + decodable codec mp1v -> probably. */
    a = ns_media_type_support("video/mpeg; codecs=\"mp1v\"",
                              NS_MEDIA_ELEMENT_VIDEO, NS_MEDIA_SOURCE_FILE);
    if (a != NS_MEDIA_PROBABLY) return 93;

    /* 4: video/mp4 without codecs -> maybe (MSE stub reports unsupported). */
    a = ns_media_type_support("video/mp4", NS_MEDIA_ELEMENT_VIDEO,
                              NS_MEDIA_SOURCE_FILE);
    if (a != NS_MEDIA_MAYBE) return 94;

    /* 5: answer string mapping. */
    s = ns_media_answer_string(NS_MEDIA_MAYBE);
    if (strcmp(s, "maybe") != 0) return 95;
    s = ns_media_answer_string(NS_MEDIA_PROBABLY);
    if (strcmp(s, "probably") != 0) return 96;

    /* 6: select_source skips the unsupported <source>, takes the next one. */
    c1.parent = 0; c1.first_child = 0; c1.last_child = 0;
    c1.prev_sibling = 0; c1.next_sibling = &c2;
    c1.name = 0; c1.text = 0;
    c1.kind = NS_NODE_ELEMENT; c1.tag = NS_TAG_SOURCE;
    c1.attr_src = "bad.ogg"; c1.attr_type = "audio/ogg";

    c2.parent = 0; c2.first_child = 0; c2.last_child = 0;
    c2.prev_sibling = &c1; c2.next_sibling = 0;
    c2.name = 0; c2.text = 0;
    c2.kind = NS_NODE_ELEMENT; c2.tag = NS_TAG_SOURCE;
    c2.attr_src = "ok.mp4"; c2.attr_type = "video/mp4";

    el.parent = 0; el.first_child = &c1; el.last_child = &c2;
    el.prev_sibling = 0; el.next_sibling = 0;
    el.name = 0; el.text = 0;
    el.kind = NS_NODE_ELEMENT; el.tag = NS_TAG_AUDIO;
    el.attr_src = 0; el.attr_type = 0;

    r = ns_media_select_source(&el);
    if (r == 0) return 97;
    if (strcmp(r, "ok.mp4") != 0) return 98;

    return 42;
}
