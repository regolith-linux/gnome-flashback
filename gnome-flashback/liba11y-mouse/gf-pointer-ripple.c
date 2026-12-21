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

#include "config.h"
#include "gf-pointer-ripple.h"

#include <math.h>

/* Logical size of the ripple window (it is square and centred on the
 * pointer) and the length of the animation.
 */
#define RIPPLE_SIZE 96
#define RIPPLE_DURATION_MS 900

/* Three rings that start one after the other and grow outwards. */
#define RING_COUNT 3
#define RING_DELAY 0.12

#define RIPPLE_DATA_KEY "gf-ripple-data"

typedef struct
{
  gint64   start_time;
  gboolean composited;
  guint    timeout_id;
  guint    tick_id;
} RippleData;

static void
ripple_data_free (gpointer user_data)
{
  RippleData *data;

  data = user_data;

  if (data->timeout_id != 0)
    g_source_remove (data->timeout_id);

  g_free (data);
}

static double
ripple_progress (RippleData *data)
{
  double progress;

  progress = (g_get_monotonic_time () - data->start_time) /
             (RIPPLE_DURATION_MS * 1000.0);

  return CLAMP (progress, 0.0, 1.0);
}

static gboolean
draw_cb (GtkWidget *widget,
         cairo_t   *cr,
         gpointer   user_data)
{
  RippleData *data;
  double progress;
  double center;
  double max_radius;
  int i;

  data = user_data;
  progress = ripple_progress (data);
  center = RIPPLE_SIZE / 2.0;
  max_radius = RIPPLE_SIZE / 2.0 - 2.0;

  cairo_save (cr);
  cairo_set_operator (cr, CAIRO_OPERATOR_SOURCE);

  if (data->composited)
    cairo_set_source_rgba (cr, 0.0, 0.0, 0.0, 0.0);
  else
    cairo_set_source_rgb (cr, 0.11, 0.33, 0.62);

  cairo_paint (cr);
  cairo_restore (cr);

  for (i = 0; i < RING_COUNT; i++)
    {
      double ring_progress;
      double radius;
      double alpha;

      ring_progress = (progress - i * RING_DELAY) / (1.0 - i * RING_DELAY);
      if (ring_progress <= 0.0 || ring_progress >= 1.0)
        continue;

      radius = max_radius * (0.15 + 0.85 * ring_progress);
      alpha = 1.0 - ring_progress;

      cairo_new_path (cr);
      cairo_arc (cr, center, center, radius, 0, 2 * G_PI);

      if (data->composited)
        {
          cairo_set_source_rgba (cr, 0.21, 0.52, 0.89, 0.30 * alpha);
          cairo_fill_preserve (cr);
          cairo_set_source_rgba (cr, 0.21, 0.52, 0.89, 0.90 * alpha);
        }
      else
        {
          double shade;

          shade = 0.55 + 0.45 * alpha;
          cairo_set_source_rgb (cr, 0.21 * shade + 0.79 * (1 - shade),
                                0.52 * shade + 0.48 * (1 - shade),
                                0.89 * shade + 0.11 * (1 - shade));
        }

      cairo_set_line_width (cr, 3.0);
      cairo_stroke (cr);
    }

  return TRUE;
}

static gboolean
tick_cb (GtkWidget     *widget,
         GdkFrameClock *frame_clock,
         gpointer       user_data)
{
  gtk_widget_queue_draw (widget);

  return G_SOURCE_CONTINUE;
}

static gboolean
finished_cb (gpointer user_data)
{
  GtkWidget *window;
  RippleData *data;

  window = GTK_WIDGET (user_data);
  data = g_object_get_data (G_OBJECT (window), RIPPLE_DATA_KEY);
  data->timeout_id = 0;

  if (data->tick_id != 0)
    {
      gtk_widget_remove_tick_callback (window, data->tick_id);
      data->tick_id = 0;
    }

  gtk_widget_hide (window);
  gdk_display_flush (gtk_widget_get_display (window));

  return G_SOURCE_REMOVE;
}

static void
destroy_cb (GtkWidget *widget,
            gpointer   user_data)
{
  RippleData *data;

  data = user_data;

  if (data->timeout_id != 0)
    {
      g_source_remove (data->timeout_id);
      data->timeout_id = 0;
    }

  if (data->tick_id != 0)
    {
      gtk_widget_remove_tick_callback (widget, data->tick_id);
      data->tick_id = 0;
    }
}

/* A disc made of one rectangle per scanline, used as the window shape
 * when there is no compositing manager to blend a translucent window.
 */
static cairo_region_t *
create_disc_region (int size)
{
  cairo_region_t *region;
  double radius;
  int y;

  region = cairo_region_create ();
  radius = size / 2.0;

  for (y = 0; y < size; y++)
    {
      cairo_rectangle_int_t rect;
      double dy;
      double half;

      dy = y + 0.5 - radius;
      half = sqrt (MAX (radius * radius - dy * dy, 0.0));

      rect.x = (int) floor (radius - half);
      rect.y = y;
      rect.width = (int) ceil (radius + half) - rect.x;
      rect.height = 1;

      if (rect.width > 0)
        cairo_region_union_rectangle (region, &rect);
    }

  return region;
}

GtkWidget *
gf_pointer_ripple_new (void)
{
  GtkWidget *window;
  GdkScreen *screen;
  GdkVisual *visual;
  RippleData *data;
  cairo_region_t *input_region;

  window = gtk_window_new (GTK_WINDOW_POPUP);
  screen = gtk_widget_get_screen (window);

  data = g_new0 (RippleData, 1);
  data->composited = gdk_screen_is_composited (screen);

  g_object_set_data_full (G_OBJECT (window), RIPPLE_DATA_KEY,
                          data, ripple_data_free);

  visual = gdk_screen_get_rgba_visual (screen);
  if (data->composited && visual != NULL)
    gtk_widget_set_visual (window, visual);
  else
    data->composited = FALSE;

  gtk_window_set_type_hint (GTK_WINDOW (window),
                            GDK_WINDOW_TYPE_HINT_NOTIFICATION);
  gtk_window_set_accept_focus (GTK_WINDOW (window), FALSE);
  gtk_widget_set_app_paintable (window, TRUE);
  gtk_widget_set_size_request (window, RIPPLE_SIZE, RIPPLE_SIZE);
  gtk_window_resize (GTK_WINDOW (window), RIPPLE_SIZE, RIPPLE_SIZE);

  g_signal_connect (window, "draw", G_CALLBACK (draw_cb), data);
  g_signal_connect (window, "destroy", G_CALLBACK (destroy_cb), data);

  gtk_widget_realize (window);

  /* Clicks must reach whatever is below the ripple. */
  input_region = cairo_region_create ();
  gtk_widget_input_shape_combine_region (window, input_region);
  cairo_region_destroy (input_region);

  if (!data->composited)
    {
      cairo_region_t *shape;

      shape = create_disc_region (RIPPLE_SIZE);
      gtk_widget_shape_combine_region (window, shape);
      cairo_region_destroy (shape);
    }

  return window;
}

void
gf_pointer_ripple_play (GtkWidget *ripple,
                        int        x,
                        int        y)
{
  RippleData *data;
  int scale;

  data = g_object_get_data (G_OBJECT (ripple), RIPPLE_DATA_KEY);
  g_return_if_fail (data != NULL);

  if (data->timeout_id != 0)
    g_source_remove (data->timeout_id);

  if (gtk_widget_get_visible (ripple))
    gtk_widget_hide (ripple);

  data->start_time = g_get_monotonic_time ();

  /* X and Y are device pixels of the root window. */
  scale = gtk_widget_get_scale_factor (ripple);
  if (scale < 1)
    scale = 1;

  gtk_window_move (GTK_WINDOW (ripple),
                   x / scale - RIPPLE_SIZE / 2,
                   y / scale - RIPPLE_SIZE / 2);

  if (data->tick_id == 0)
    data->tick_id = gtk_widget_add_tick_callback (ripple, tick_cb, NULL, NULL);

  data->timeout_id = g_timeout_add (RIPPLE_DURATION_MS, finished_cb, ripple);
  g_source_set_name_by_id (data->timeout_id, "[gnome-flashback] ripple");

  gtk_widget_show (ripple);
  gdk_display_flush (gtk_widget_get_display (ripple));
}
