/*
 * Copyright (C) 2026 Regolith Linux contributors
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <http://www.gnu.org/licenses/>.
 */

#ifndef GF_POINTER_RIPPLE_H
#define GF_POINTER_RIPPLE_H

#include <gtk/gtk.h>

G_BEGIN_DECLS

/* Creates the ripple window, realized but hidden, so that showing it later
 * only has to move and map it.
 */
GtkWidget *gf_pointer_ripple_new  (void);

/* Plays a short, input-transparent ripple centred on (x, y) in root window
 * coordinates; the window hides itself again when the animation ends.
 */
void       gf_pointer_ripple_play (GtkWidget *ripple,
                                   int        x,
                                   int        y);

G_END_DECLS

#endif
