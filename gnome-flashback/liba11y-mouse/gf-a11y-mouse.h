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

#ifndef GF_A11Y_MOUSE_H
#define GF_A11Y_MOUSE_H

#include <glib-object.h>

G_BEGIN_DECLS

/* Returns TRUE while the screen is locked; no click is synthesized and no
 * ripple is shown then.
 */
typedef gboolean (* GfA11yMouseLockedFunc) (gpointer user_data);

#define GF_TYPE_A11Y_MOUSE (gf_a11y_mouse_get_type ())
G_DECLARE_FINAL_TYPE (GfA11yMouse, gf_a11y_mouse, GF, A11Y_MOUSE, GObject)

GfA11yMouse *gf_a11y_mouse_new             (void);

void         gf_a11y_mouse_set_locked_func (GfA11yMouse           *self,
                                            GfA11yMouseLockedFunc  func,
                                            gpointer               user_data);

G_END_DECLS

#endif
