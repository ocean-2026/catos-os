/* dom.h -- minimal CatOS-side DOM shim for the lifted media_types module.
 *
 * Our own stand-in, not the upstream dom.h.  Only the fields/APIs that the
 * lifted media_types.c actually touch are modelled: parent/child/sibling
 * links, element kind + tag, and two flat attribute strings ("src", "type").
 */
#ifndef NS_SHIM_DOM_H
#define NS_SHIM_DOM_H

typedef unsigned short ns_tag;
typedef enum { NS_NODE_ELEMENT = 1 } ns_node_kind;

typedef struct ns_node {
    struct ns_node *parent;
    struct ns_node *first_child;
    struct ns_node *last_child;
    struct ns_node *prev_sibling;
    struct ns_node *next_sibling;
    char *name;
    char *text;
    ns_node_kind kind;
    ns_tag tag;
    char *attr_src;
    char *attr_type;
} ns_node;

#define NS_TAG_AUDIO  1
#define NS_TAG_SOURCE 2

int ns_node_is_tag(const ns_node *n, ns_tag tag);
const char *ns_element_get_attr(const ns_node *el, const char *name);

#endif
