// ALFP 0 — drawing order of actors and translations into coordinates of the world.
#include "actor_types.h"

#pragma GCC optimize("no-ipa-ra")

// The comparison covers all +8 byte, including OAM-off-priority bits.
int actor_draws_after(Actor *const *a, Actor *const *b) {
    if ((*a)->flags != (*b)->flags)
        return (*a)->flags > (*b)->flags;
    return (*a)->bottom < (*b)->bottom;
}

static inline void swap_actors(Actor **a, Actor **b) {
    Actor *temp = *a;
    *a = *b;
    *b = temp;
}

// Both terminals are included. Keep the exchanges of the original sorting even for
// the equal keys, because the order of the superimposed sprites is visible.
__attribute__((optimize("O2"))) void sort_visible_actors(Actor **first, Actor **last) {
    while (first < last) {
        Actor **middle = first + (last - first) / 2;
        if (actor_draws_after(middle, first))
            swap_actors(middle, first);
        if (actor_draws_after(first, last))
            swap_actors(first, last);
        if (middle == first)
            return;

        Actor **left = first, **right = last;
        for (;;) {
            while (actor_draws_after(right, first))
                --right;
            do
                ++left;
            while (left < right && actor_draws_after(first, left));
            if (left >= right)
                break;
            swap_actors(left, right);
            --right;
        }
        swap_actors(first, right);

        // Only the smallest partition uses an additional stack level.
        if (right - first < last - right) {
            if (right - first > 1)
                sort_visible_actors(first, right - 1);
            first = right + 1;
        } else {
            if (last - right > 1)
                sort_visible_actors(right + 1, last);
            last = right - 1;
        }
    }
}

Point *add_points(Point *out, const Point *a, const Point *b) {
    *out = (Point){a->x + b->x, a->y + b->y};
    return out;
}

Rect *translate_rect(Rect *out, const Rect *rect, const Point *delta) {
    *out = (Rect){rect->left + delta->x, rect->top + delta->y, rect->right + delta->x,
                  rect->bottom + delta->y};
    return out + 1;
}
