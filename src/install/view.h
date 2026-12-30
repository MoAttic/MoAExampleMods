/* What the window of the wizard shows, as a list of shapes from back to front. Each system paints the same list, so both show one wizard. */
#ifndef INSTALL_VIEW_H
#define INSTALL_VIEW_H

#include "install/wizard.h"

enum { VIEW_WIDTH = 860, VIEW_HEIGHT = 560, VIEW_WHEEL = 48 };

typedef struct {
    int x, y, w, h;
} Area;

typedef enum { SHAPE_BOX, SHAPE_ROUND, SHAPE_TEXT } ShapeKind;

typedef struct {
    ShapeKind kind;
    Area area; /* of a text only the place of its top left corner */
    int size;  /* the radius of the corners, or the height of the letters */
    uint32_t colour; /* 0xRRGGBB */
    char text[256];
} Shape;

typedef struct {
    Act act;
    size_t index;
    Area area;
    bool enabled;
} Target;

/* How wide a system draws a text of a size, in the pixels of the view. */
typedef struct {
    int (*width)(void *context, int size, const char *text);
    void *context;
} Measure;

typedef struct {
    Measure measure;
    Shape *shapes;
    size_t shape_count, shape_room;
    Target *targets;
    size_t target_count, target_room;
} View;

/* Draws the wizard anew and holds its scroll in range. */
void view_build(View *view, Wizard *wizard);
/* The enabled target at a place, or NULL. */
[[nodiscard]] const Target *view_target(const View *view, int x, int y);
void view_free(View *view);

#endif
