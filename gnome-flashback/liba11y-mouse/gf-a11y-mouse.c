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

/*
 * Mouse accessibility for the X11 session: simulated secondary click,
 * hover (dwell) click and Locate Pointer, driven by the
 * org.gnome.desktop.a11y.mouse and org.gnome.desktop.interface settings.
 *
 * The module listens to XInput2 raw events on the root window of its own
 * X connection (raw events keep arriving during grabs and never take input
 * away from clients) and synthesizes clicks with XTest, so they reach the
 * window under the pointer exactly like physical clicks. Because XTest
 * input from other clients arrives through the same virtual device, the
 * module recognises its own clicks by remembering what it injected and the
 * request serial it was injected with, and swallowing the matching raw
 * events.
 */

#include "config.h"
#include "gf-a11y-mouse.h"

#include <gdesktop-enums.h>
#include <gdk/gdkx.h>
#include <gio/gio.h>
#include <gtk/gtk.h>
#include <math.h>
#include <stdlib.h>
#include <X11/XKBlib.h>
#include <X11/Xlib.h>
#include <X11/keysym.h>
#include <X11/extensions/XInput2.h>
#include <X11/extensions/XTest.h>

#include "gf-pointer-ripple.h"

#define A11Y_MOUSE_SCHEMA "org.gnome.desktop.a11y.mouse"
#define INTERFACE_SCHEMA "org.gnome.desktop.interface"

#define MOUSE_A11Y_BUS_NAME "org.gnome.Flashback.MouseA11y"
#define MOUSE_A11Y_OBJECT_PATH "/org/gnome/Flashback/MouseA11y"
#define MOUSE_A11Y_INTERFACE "org.gnome.Flashback.MouseA11y"

/* How often the pointer position is sampled while a click assist feature
 * is on, in addition to sampling on every raw motion event. This also
 * catches pointer moves that produce no raw motion (warps, absolute
 * devices).
 */
#define POLL_INTERVAL_MS 25

/* An injected event that has not come back after this long is forgotten. */
#define OWN_EVENT_TIMEOUT_US (2 * G_USEC_PER_SEC)

typedef enum
{
  CLICK_TYPE_PRIMARY,
  CLICK_TYPE_DOUBLE,
  CLICK_TYPE_DRAG,
  CLICK_TYPE_SECONDARY,
  CLICK_TYPE_NONE
} ClickType;

static const char *click_type_names[] =
{
  "primary",
  "double",
  "drag",
  "secondary"
};

typedef enum
{
  /* Waiting for the pointer to move away from the anchor spot. */
  HOVER_STATE_IDLE,
  /* The pointer is resting; the timer runs until dwell-time is reached. */
  HOVER_STATE_RESTING,
  /* Gesture mode: waiting for the direction movement after a rest. */
  HOVER_STATE_GESTURE
} HoverState;

typedef struct
{
  int           button;
  gboolean      press;
  unsigned long serial;
  gint64        time;
} OwnEvent;

typedef struct
{
  GSource      source;
  GPollFD      poll_fd;
  GfA11yMouse *self;
} XEventSource;

struct _GfA11yMouse
{
  GObject                parent;

  GSettings             *mouse_settings;
  GSettings             *interface_settings;

  GfA11yMouseLockedFunc  locked_func;
  gpointer               locked_data;

  Display               *xdisplay;
  Window                 root;
  int                    xi_opcode;
  GSource               *x_source;
  guint                  poll_id;

  int                    pointer_x;
  int                    pointer_y;

  /* Clicks injected by this module whose raw events did not come back
   * yet.
   */
  GQueue                 own_events;

  /* Physical (not injected) buttons currently held, scroll excluded. */
  guint32                held_buttons;

  /* Keys currently held, by keycode. */
  guint8                 keys_down[32];

  /* Simulated secondary click. */
  gboolean               secondary_pending;
  gint64                 secondary_start;
  int                    secondary_x;
  int                    secondary_y;

  /* Hover click. */
  HoverState             hover_state;
  gboolean               hover_blocked;
  int                    anchor_x;
  int                    anchor_y;
  int                    rest_x;
  int                    rest_y;
  gint64                 rest_start;
  guint                  hover_timeout_id;
  gboolean               dragging;
  gboolean               drag_from_click_type;

  ClickType              click_type;

  /* Locate Pointer. */
  gboolean               ctrl_armed;
  GtkWidget             *ripple;

  /* D-Bus. */
  guint                  bus_name_id;
  GDBusConnection       *connection;
  guint                  object_id;
  GDBusNodeInfo         *node_info;
};

G_DEFINE_TYPE (GfA11yMouse, gf_a11y_mouse, G_TYPE_OBJECT)

static const char introspection_xml[] =
  "<node>"
  "  <interface name='" MOUSE_A11Y_INTERFACE "'>"
  "    <property name='ClickType' type='s' access='readwrite'/>"
  "  </interface>"
  "</node>";

static void handle_pointer (GfA11yMouse *self,
                            int          x,
                            int          y);

static gboolean
is_locked (GfA11yMouse *self)
{
  if (self->locked_func == NULL)
    return FALSE;

  return self->locked_func (self->locked_data);
}

static gboolean
secondary_enabled (GfA11yMouse *self)
{
  return g_settings_get_boolean (self->mouse_settings,
                                 "secondary-click-enabled");
}

static gboolean
dwell_enabled (GfA11yMouse *self)
{
  return g_settings_get_boolean (self->mouse_settings, "dwell-click-enabled");
}

static gint64
setting_duration_us (GfA11yMouse *self,
                     const char  *key)
{
  double seconds;

  seconds = g_settings_get_double (self->mouse_settings, key);

  return (gint64) (1000 * seconds) * 1000;
}

/* The pointer has moved when it is strictly farther than dwell-threshold
 * from the reference spot.
 */
static gboolean
has_moved (GfA11yMouse *self,
           int          x,
           int          y,
           int          ref_x,
           int          ref_y)
{
  gint64 threshold;
  gint64 dx;
  gint64 dy;

  threshold = g_settings_get_int (self->mouse_settings, "dwell-threshold");
  dx = x - ref_x;
  dy = y - ref_y;

  return dx * dx + dy * dy > threshold * threshold;
}

static void
emit_click_type_changed (GfA11yMouse *self)
{
  GVariantBuilder builder;

  if (self->connection == NULL || self->object_id == 0)
    return;

  g_variant_builder_init (&builder, G_VARIANT_TYPE ("a{sv}"));
  g_variant_builder_add (&builder, "{sv}", "ClickType",
                         g_variant_new_string (click_type_names[self->click_type]));

  g_dbus_connection_emit_signal (self->connection,
                                 NULL,
                                 MOUSE_A11Y_OBJECT_PATH,
                                 "org.freedesktop.DBus.Properties",
                                 "PropertiesChanged",
                                 g_variant_new ("(sa{sv}as)",
                                                MOUSE_A11Y_INTERFACE,
                                                &builder,
                                                NULL),
                                 NULL);
}

static void
set_click_type (GfA11yMouse *self,
                ClickType    click_type)
{
  if (self->click_type == click_type)
    return;

  self->click_type = click_type;
  emit_click_type_changed (self);
}

/* Input synthesis */

static void
inject_button (GfA11yMouse *self,
               int          button,
               gboolean     press)
{
  OwnEvent *event;

  event = g_new0 (OwnEvent, 1);
  event->button = button;
  event->press = press;
  event->serial = NextRequest (self->xdisplay);
  event->time = g_get_monotonic_time ();

  g_queue_push_tail (&self->own_events, event);

  XTestFakeButtonEvent (self->xdisplay, button, press, CurrentTime);
}

static void
inject_clicks (GfA11yMouse *self,
               int          button,
               int          count)
{
  int i;

  for (i = 0; i < count; i++)
    {
      inject_button (self, button, True);
      inject_button (self, button, False);
    }

  XFlush (self->xdisplay);
}

static void
release_drag (GfA11yMouse *self)
{
  gboolean from_click_type;

  if (!self->dragging)
    return;

  from_click_type = self->drag_from_click_type;
  self->dragging = FALSE;
  self->drag_from_click_type = FALSE;

  if (self->xdisplay != NULL)
    {
      inject_button (self, 1, False);
      XFlush (self->xdisplay);
    }

  if (from_click_type)
    set_click_type (self, CLICK_TYPE_PRIMARY);
}

static void
perform_click (GfA11yMouse *self,
               ClickType    click_type,
               gboolean     from_click_type)
{
  switch (click_type)
    {
      case CLICK_TYPE_PRIMARY:
        inject_clicks (self, 1, 1);
        break;

      case CLICK_TYPE_DOUBLE:
        inject_clicks (self, 1, 2);
        if (from_click_type)
          set_click_type (self, CLICK_TYPE_PRIMARY);
        break;

      case CLICK_TYPE_SECONDARY:
        inject_clicks (self, 3, 1);
        if (from_click_type)
          set_click_type (self, CLICK_TYPE_PRIMARY);
        break;

      case CLICK_TYPE_DRAG:
        inject_button (self, 1, True);
        XFlush (self->xdisplay);
        self->dragging = TRUE;
        self->drag_from_click_type = from_click_type;
        break;

      case CLICK_TYPE_NONE:
      default:
        break;
    }
}

/* Returns TRUE and forgets the entry when the raw event is one this module
 * injected. Raw events carry the serial of the last request of this
 * connection the server had processed, so an injected event can never
 * carry a serial older than the request that injected it.
 */
static gboolean
consume_own_event (GfA11yMouse   *self,
                   int            button,
                   gboolean       press,
                   unsigned long  serial)
{
  gint64 now;
  GList *l;

  now = g_get_monotonic_time ();

  while (!g_queue_is_empty (&self->own_events))
    {
      OwnEvent *head;

      head = g_queue_peek_head (&self->own_events);
      if (now - head->time < OWN_EVENT_TIMEOUT_US)
        break;

      g_free (g_queue_pop_head (&self->own_events));
    }

  for (l = self->own_events.head; l != NULL; l = l->next)
    {
      OwnEvent *event;

      event = l->data;

      if (event->button == button &&
          event->press == press &&
          serial >= event->serial)
        {
          g_queue_delete_link (&self->own_events, l);
          g_free (event);

          return TRUE;
        }
    }

  return FALSE;
}

/* Pointer tracking */

static gboolean
query_pointer (GfA11yMouse *self,
               int         *x,
               int         *y)
{
  Window root;
  Window child;
  int win_x;
  int win_y;
  unsigned int mask;

  if (self->xdisplay == NULL)
    return FALSE;

  return XQueryPointer (self->xdisplay, self->root, &root, &child,
                        x, y, &win_x, &win_y, &mask);
}

static void
update_pointer (GfA11yMouse *self)
{
  int x;
  int y;

  if (query_pointer (self, &x, &y))
    handle_pointer (self, x, y);
}

/* Hover click */

static void
hover_stop_timer (GfA11yMouse *self)
{
  if (self->hover_timeout_id != 0)
    {
      g_source_remove (self->hover_timeout_id);
      self->hover_timeout_id = 0;
    }
}

/* Back to waiting for a move beyond the threshold from (x, y). */
static void
hover_reset (GfA11yMouse *self,
             int          x,
             int          y)
{
  hover_stop_timer (self);

  self->hover_state = HOVER_STATE_IDLE;
  self->anchor_x = x;
  self->anchor_y = y;
}

static gboolean hover_timeout_cb (gpointer user_data);

/* (Re)arms the timer for the rest or gesture period that started at
 * rest_start, using the current dwell-time, so a changed dwell-time also
 * applies to a period that is already running.
 */
static void
hover_schedule (GfA11yMouse *self)
{
  gint64 remaining;

  hover_stop_timer (self);

  remaining = self->rest_start + setting_duration_us (self, "dwell-time") -
              g_get_monotonic_time ();

  if (remaining < 0)
    remaining = 0;

  self->hover_timeout_id = g_timeout_add ((guint) ((remaining + 999) / 1000),
                                          hover_timeout_cb,
                                          self);

  g_source_set_name_by_id (self->hover_timeout_id,
                           "[gnome-flashback] hover_timeout_cb");
}

static void
hover_start_rest (GfA11yMouse *self,
                  int          x,
                  int          y)
{
  self->hover_state = HOVER_STATE_RESTING;
  self->rest_x = x;
  self->rest_y = y;
  self->rest_start = g_get_monotonic_time ();

  hover_schedule (self);
}

static ClickType
gesture_click_type (GfA11yMouse              *self,
                    GDesktopMouseDwellDirection direction)
{
  if (g_settings_get_enum (self->mouse_settings,
                           "dwell-gesture-single") == (int) direction)
    return CLICK_TYPE_PRIMARY;

  if (g_settings_get_enum (self->mouse_settings,
                           "dwell-gesture-double") == (int) direction)
    return CLICK_TYPE_DOUBLE;

  if (g_settings_get_enum (self->mouse_settings,
                           "dwell-gesture-drag") == (int) direction)
    return CLICK_TYPE_DRAG;

  if (g_settings_get_enum (self->mouse_settings,
                           "dwell-gesture-secondary") == (int) direction)
    return CLICK_TYPE_SECONDARY;

  return CLICK_TYPE_NONE;
}

static void
hover_gesture_done (GfA11yMouse *self,
                    int          dx,
                    int          dy)
{
  GDesktopMouseDwellDirection direction;
  ClickType click_type;
  int x;
  int y;

  /* The dominant axis wins, ties count as vertical; directions are the
   * ones the pointer moved in.
   */
  if (abs (dx) > abs (dy))
    {
      direction = dx > 0 ? G_DESKTOP_MOUSE_DWELL_DIRECTION_RIGHT
                         : G_DESKTOP_MOUSE_DWELL_DIRECTION_LEFT;
    }
  else
    {
      direction = dy > 0 ? G_DESKTOP_MOUSE_DWELL_DIRECTION_DOWN
                         : G_DESKTOP_MOUSE_DWELL_DIRECTION_UP;
    }

  click_type = gesture_click_type (self, direction);
  x = self->rest_x;
  y = self->rest_y;

  hover_reset (self, x, y);

  if (is_locked (self))
    return;

  /* Put the pointer back where it rested. A warp produces no raw motion,
   * so this does not start a new rest.
   */
  XWarpPointer (self->xdisplay, None, self->root, 0, 0, 0, 0, x, y);
  self->pointer_x = x;
  self->pointer_y = y;

  perform_click (self, click_type, FALSE);
  XFlush (self->xdisplay);
}

/* The gesture window of a rest closes dwell-time (read live) after it
 * opened; movement seen after that never selects an action.
 */
static gboolean
gesture_expired (GfA11yMouse *self)
{
  return g_get_monotonic_time () - self->rest_start >=
         setting_duration_us (self, "dwell-time");
}

static void
hover_rest_done (GfA11yMouse *self)
{
  int x;
  int y;

  x = self->pointer_x;
  y = self->pointer_y;

  if (is_locked (self))
    {
      hover_reset (self, x, y);
      return;
    }

  /* The rest that follows a hover drag releases it, in both modes. */
  if (self->dragging)
    {
      hover_reset (self, x, y);
      release_drag (self);

      /* Buttons still held block ordinary rests until they are all up and
       * the pointer has moved again.
       */
      if (self->held_buttons != 0)
        self->hover_blocked = TRUE;

      return;
    }

  if (g_settings_get_enum (self->mouse_settings, "dwell-mode") ==
      G_DESKTOP_MOUSE_DWELL_MODE_GESTURE)
    {
      /* The gesture period starts now and lasts dwell-time. */
      self->hover_state = HOVER_STATE_GESTURE;
      self->rest_x = x;
      self->rest_y = y;
      self->rest_start = g_get_monotonic_time ();

      hover_schedule (self);
      return;
    }

  hover_reset (self, x, y);
  perform_click (self, self->click_type, TRUE);
}

static gboolean
hover_timeout_cb (gpointer user_data)
{
  GfA11yMouse *self;
  gint64 elapsed;

  self = GF_A11Y_MOUSE (user_data);
  self->hover_timeout_id = 0;

  /* A gesture window that has closed selects nothing, even if motion that
   * arrived late is waiting to be read.
   */
  if (self->hover_state == HOVER_STATE_GESTURE && gesture_expired (self))
    {
      hover_reset (self, self->rest_x, self->rest_y);
      return G_SOURCE_REMOVE;
    }

  /* Take the latest position first; a move restarts the period. */
  update_pointer (self);

  if (self->hover_timeout_id != 0 || self->hover_state == HOVER_STATE_IDLE)
    return G_SOURCE_REMOVE;

  elapsed = g_get_monotonic_time () - self->rest_start;
  if (elapsed < setting_duration_us (self, "dwell-time"))
    {
      hover_schedule (self);
      return G_SOURCE_REMOVE;
    }

  if (self->hover_state == HOVER_STATE_RESTING)
    {
      hover_rest_done (self);
    }
  else if (self->hover_state == HOVER_STATE_GESTURE)
    {
      /* No direction was given in time: no action for this rest. */
      hover_reset (self, self->rest_x, self->rest_y);
    }

  return G_SOURCE_REMOVE;
}

static void
hover_motion (GfA11yMouse *self,
              int          x,
              int          y)
{
  if (!dwell_enabled (self))
    return;

  switch (self->hover_state)
    {
      case HOVER_STATE_GESTURE:
        if (gesture_expired (self))
          hover_reset (self, self->rest_x, self->rest_y);
        else if (has_moved (self, x, y, self->rest_x, self->rest_y))
          hover_gesture_done (self, x - self->rest_x, y - self->rest_y);
        break;

      case HOVER_STATE_RESTING:
        if (has_moved (self, x, y, self->rest_x, self->rest_y))
          hover_start_rest (self, x, y);
        break;

      case HOVER_STATE_IDLE:
        /* Held buttons block ordinary rests, but not the rest that
         * finishes a hover drag.
         */
        if (!self->dragging &&
            (self->hover_blocked || self->held_buttons != 0))
          break;

        if (has_moved (self, x, y, self->anchor_x, self->anchor_y))
          hover_start_rest (self, x, y);
        break;

      default:
        break;
    }
}

/* A physical button press throws the current rest away; no new ordinary
 * rest starts until every button is up and the pointer has moved again.
 * While a hover drag is in progress a moved rest may still finish it.
 */
static void
hover_button_pressed (GfA11yMouse *self)
{
  hover_reset (self, self->pointer_x, self->pointer_y);

  if (!self->dragging)
    self->hover_blocked = TRUE;
}

static void
hover_buttons_released (GfA11yMouse *self)
{
  if (!self->hover_blocked)
    return;

  self->hover_blocked = FALSE;
  hover_reset (self, self->pointer_x, self->pointer_y);
}

/* Event handling */

static void
handle_pointer (GfA11yMouse *self,
                int          x,
                int          y)
{
  self->pointer_x = x;
  self->pointer_y = y;

  if (self->secondary_pending &&
      has_moved (self, x, y, self->secondary_x, self->secondary_y))
    self->secondary_pending = FALSE;

  hover_motion (self, x, y);
}

static gboolean
is_scroll_button (int button)
{
  return button >= 4 && button <= 7;
}

static void
handle_button_press (GfA11yMouse *self,
                     int          button)
{
  self->ctrl_armed = FALSE;

  update_pointer (self);

  if (!is_scroll_button (button) && button > 0 && button < 32)
    self->held_buttons |= 1u << button;

  if (button == 1)
    {
      self->secondary_pending = secondary_enabled (self);
      self->secondary_start = g_get_monotonic_time ();
      self->secondary_x = self->pointer_x;
      self->secondary_y = self->pointer_y;
    }
  else
    {
      self->secondary_pending = FALSE;
    }

  hover_button_pressed (self);
}

static void
handle_button_release (GfA11yMouse *self,
                       int          button)
{
  self->ctrl_armed = FALSE;

  update_pointer (self);

  if (!is_scroll_button (button) && button > 0 && button < 32)
    self->held_buttons &= ~(1u << button);

  if (button == 1 && self->secondary_pending)
    {
      gint64 held;

      self->secondary_pending = FALSE;
      held = g_get_monotonic_time () - self->secondary_start;

      if (secondary_enabled (self) &&
          held >= setting_duration_us (self, "secondary-click-time") &&
          !is_locked (self))
        inject_clicks (self, 3, 1);
    }

  if (self->held_buttons == 0)
    hover_buttons_released (self);
}

static gboolean
key_is_down (GfA11yMouse *self,
             int          keycode)
{
  if (keycode < 0 || keycode > 255)
    return FALSE;

  return (self->keys_down[keycode / 8] & (1 << (keycode % 8))) != 0;
}

static void
set_key_down (GfA11yMouse *self,
              int          keycode,
              gboolean     down)
{
  if (keycode < 0 || keycode > 255)
    return;

  if (down)
    self->keys_down[keycode / 8] |= 1 << (keycode % 8);
  else
    self->keys_down[keycode / 8] &= ~(1 << (keycode % 8));
}

static KeySym
keycode_to_keysym (GfA11yMouse *self,
                   int          keycode)
{
  return XkbKeycodeToKeysym (self->xdisplay, keycode, 0, 0);
}

static gboolean
is_modifier_keysym (KeySym keysym)
{
  switch (keysym)
    {
      case XK_Shift_L:
      case XK_Shift_R:
      case XK_Control_L:
      case XK_Control_R:
      case XK_Alt_L:
      case XK_Alt_R:
      case XK_Meta_L:
      case XK_Meta_R:
      case XK_Super_L:
      case XK_Super_R:
      case XK_Hyper_L:
      case XK_Hyper_R:
      case XK_ISO_Level3_Shift:
      case XK_ISO_Level5_Shift:
      case XK_Mode_switch:
        return TRUE;

      default:
        break;
    }

  return FALSE;
}

static gboolean
other_modifier_down (GfA11yMouse *self,
                     int          keycode)
{
  int i;

  for (i = 0; i < 256; i++)
    {
      if (i == keycode || !key_is_down (self, i))
        continue;

      if (is_modifier_keysym (keycode_to_keysym (self, i)))
        return TRUE;
    }

  return FALSE;
}

static void
show_ripple (GfA11yMouse *self)
{
  int x;
  int y;

  if (!g_settings_get_boolean (self->interface_settings, "locate-pointer"))
    return;

  if (is_locked (self))
    return;

  if (!query_pointer (self, &x, &y))
    return;

  if (self->ripple == NULL)
    self->ripple = gf_pointer_ripple_new ();

  gf_pointer_ripple_play (self->ripple, x, y);
}

static void
interface_settings_changed_cb (GSettings   *settings,
                               const char  *key,
                               GfA11yMouse *self)
{
  if (g_strcmp0 (key, "locate-pointer") != 0)
    return;

  if (g_settings_get_boolean (settings, "locate-pointer"))
    {
      if (self->ripple == NULL && self->xdisplay != NULL)
        self->ripple = gf_pointer_ripple_new ();

      return;
    }

  /* Switched off: forget a pending Control_L tap and take down the ripple
   * at once; destroying it also removes its animation sources.
   */
  self->ctrl_armed = FALSE;
  g_clear_pointer (&self->ripple, gtk_widget_destroy);
}

static void
handle_key_press (GfA11yMouse *self,
                  int          keycode,
                  gboolean     repeat)
{
  if (keycode_to_keysym (self, keycode) == XK_Control_L)
    {
      /* Auto-repeat of a held Control_L keeps the current state. */
      if (!repeat && !key_is_down (self, keycode))
        self->ctrl_armed = !other_modifier_down (self, keycode);
    }
  else
    {
      self->ctrl_armed = FALSE;
    }

  set_key_down (self, keycode, TRUE);
}

static void
handle_key_release (GfA11yMouse *self,
                    int          keycode)
{
  set_key_down (self, keycode, FALSE);

  if (keycode_to_keysym (self, keycode) == XK_Control_L)
    {
      if (self->ctrl_armed)
        {
          self->ctrl_armed = FALSE;
          show_ripple (self);
        }
    }
  else
    {
      self->ctrl_armed = FALSE;
    }
}

static void
handle_xi_event (GfA11yMouse *self,
                 int          evtype,
                 XIRawEvent  *raw)
{
  switch (evtype)
    {
      case XI_RawMotion:
        update_pointer (self);
        break;

      case XI_RawButtonPress:
        if (!consume_own_event (self, raw->detail, TRUE, raw->serial))
          handle_button_press (self, raw->detail);
        break;

      case XI_RawButtonRelease:
        if (!consume_own_event (self, raw->detail, FALSE, raw->serial))
          handle_button_release (self, raw->detail);
        break;

      case XI_RawKeyPress:
        handle_key_press (self, raw->detail,
                          (raw->flags & XIKeyRepeat) != 0);
        break;

      case XI_RawKeyRelease:
        handle_key_release (self, raw->detail);
        break;

      default:
        break;
    }
}

static void
process_x_events (GfA11yMouse *self)
{
  while (self->xdisplay != NULL && XPending (self->xdisplay))
    {
      XEvent event;
      XGenericEventCookie *cookie;

      XNextEvent (self->xdisplay, &event);
      cookie = &event.xcookie;

      if (cookie->type != GenericEvent ||
          cookie->extension != self->xi_opcode ||
          !XGetEventData (self->xdisplay, cookie))
        continue;

      handle_xi_event (self, cookie->evtype, cookie->data);
      XFreeEventData (self->xdisplay, cookie);
    }
}

static gboolean
x_source_prepare (GSource *source,
                  gint    *timeout)
{
  XEventSource *x_source;

  x_source = (XEventSource *) source;
  *timeout = -1;

  return XQLength (x_source->self->xdisplay) > 0;
}

static gboolean
x_source_check (GSource *source)
{
  XEventSource *x_source;

  x_source = (XEventSource *) source;

  if (x_source->poll_fd.revents & (G_IO_IN | G_IO_HUP | G_IO_ERR))
    return TRUE;

  return XQLength (x_source->self->xdisplay) > 0;
}

static gboolean
x_source_dispatch (GSource     *source,
                   GSourceFunc  callback,
                   gpointer     user_data)
{
  XEventSource *x_source;

  x_source = (XEventSource *) source;
  process_x_events (x_source->self);

  return G_SOURCE_CONTINUE;
}

static GSourceFuncs x_source_funcs =
{
  x_source_prepare,
  x_source_check,
  x_source_dispatch,
  NULL,
  NULL,
  NULL
};

static gboolean
poll_cb (gpointer user_data)
{
  GfA11yMouse *self;

  self = GF_A11Y_MOUSE (user_data);
  update_pointer (self);

  return G_SOURCE_CONTINUE;
}

static void
update_polling (GfA11yMouse *self)
{
  gboolean needed;

  needed = self->xdisplay != NULL &&
           (secondary_enabled (self) || dwell_enabled (self));

  if (needed && self->poll_id == 0)
    {
      self->poll_id = g_timeout_add (POLL_INTERVAL_MS, poll_cb, self);
      g_source_set_name_by_id (self->poll_id, "[gnome-flashback] poll_cb");
    }
  else if (!needed && self->poll_id != 0)
    {
      g_source_remove (self->poll_id);
      self->poll_id = 0;
    }
}

static gboolean
setup_x (GfA11yMouse *self)
{
  GdkDisplay *display;
  int event_base;
  int error_base;
  int major;
  int minor;
  unsigned char mask_bits[XIMaskLen (XI_LASTEVENT)] = { 0 };
  XIEventMask mask;
  XEventSource *x_source;

  display = gdk_display_get_default ();
  if (!GDK_IS_X11_DISPLAY (display))
    return FALSE;

  /* A connection of our own: its request serials identify the clicks this
   * module injects, and its event selection does not interfere with GDK.
   */
  self->xdisplay = XOpenDisplay (gdk_display_get_name (display));
  if (self->xdisplay == NULL)
    {
      g_warning ("Could not open a connection to the X server");
      return FALSE;
    }

  if (!XQueryExtension (self->xdisplay, "XInputExtension",
                        &self->xi_opcode, &event_base, &error_base))
    {
      g_warning ("X server has no XInput extension");
      return FALSE;
    }

  major = 2;
  minor = 2;
  if (XIQueryVersion (self->xdisplay, &major, &minor) != Success ||
      (major * 100 + minor) < 201)
    {
      g_warning ("X server does not support XInput 2.1");
      return FALSE;
    }

  if (!XTestQueryExtension (self->xdisplay, &event_base, &error_base,
                            &major, &minor))
    {
      g_warning ("X server has no XTEST extension");
      return FALSE;
    }

  self->root = DefaultRootWindow (self->xdisplay);

  XISetMask (mask_bits, XI_RawMotion);
  XISetMask (mask_bits, XI_RawButtonPress);
  XISetMask (mask_bits, XI_RawButtonRelease);
  XISetMask (mask_bits, XI_RawKeyPress);
  XISetMask (mask_bits, XI_RawKeyRelease);

  mask.deviceid = XIAllMasterDevices;
  mask.mask_len = sizeof (mask_bits);
  mask.mask = mask_bits;

  XISelectEvents (self->xdisplay, self->root, &mask, 1);
  XFlush (self->xdisplay);

  self->x_source = g_source_new (&x_source_funcs, sizeof (XEventSource));
  g_source_set_name (self->x_source, "[gnome-flashback] a11y-mouse X events");

  x_source = (XEventSource *) self->x_source;
  x_source->self = self;
  x_source->poll_fd.fd = ConnectionNumber (self->xdisplay);
  x_source->poll_fd.events = G_IO_IN | G_IO_HUP | G_IO_ERR;

  g_source_add_poll (self->x_source, &x_source->poll_fd);
  g_source_attach (self->x_source, NULL);

  return TRUE;
}

static void
teardown_x (GfA11yMouse *self)
{
  if (self->x_source != NULL)
    {
      g_source_destroy (self->x_source);
      g_source_unref (self->x_source);
      self->x_source = NULL;
    }

  if (self->xdisplay != NULL)
    {
      XSync (self->xdisplay, False);
      XCloseDisplay (self->xdisplay);
      self->xdisplay = NULL;
    }
}

/* Settings */

static void
mouse_settings_changed_cb (GSettings   *settings,
                           const char  *key,
                           GfA11yMouse *self)
{
  if (g_strcmp0 (key, "secondary-click-enabled") == 0)
    {
      if (!secondary_enabled (self))
        self->secondary_pending = FALSE;
    }
  else if (g_strcmp0 (key, "dwell-click-enabled") == 0)
    {
      if (!dwell_enabled (self))
        release_drag (self);

      self->hover_blocked = self->held_buttons != 0;
      hover_reset (self, self->pointer_x, self->pointer_y);
      update_pointer (self);
      hover_reset (self, self->pointer_x, self->pointer_y);
    }
  else if (g_strcmp0 (key, "dwell-time") == 0)
    {
      if (self->hover_state != HOVER_STATE_IDLE)
        hover_schedule (self);
    }
  else if (g_strcmp0 (key, "dwell-mode") == 0)
    {
      if (self->hover_state == HOVER_STATE_GESTURE)
        hover_reset (self, self->rest_x, self->rest_y);
    }

  update_polling (self);
}

/* D-Bus */

static GVariant *
handle_get_property (GDBusConnection  *connection,
                     const char       *sender,
                     const char       *object_path,
                     const char       *interface_name,
                     const char       *property_name,
                     GError          **error,
                     gpointer          user_data)
{
  GfA11yMouse *self;

  self = GF_A11Y_MOUSE (user_data);

  if (g_strcmp0 (property_name, "ClickType") == 0)
    return g_variant_new_string (click_type_names[self->click_type]);

  g_set_error (error, G_DBUS_ERROR, G_DBUS_ERROR_UNKNOWN_PROPERTY,
               "No such property: %s", property_name);

  return NULL;
}

static gboolean
handle_set_property (GDBusConnection  *connection,
                     const char       *sender,
                     const char       *object_path,
                     const char       *interface_name,
                     const char       *property_name,
                     GVariant         *value,
                     GError          **error,
                     gpointer          user_data)
{
  GfA11yMouse *self;
  const char *name;
  guint i;

  self = GF_A11Y_MOUSE (user_data);

  if (g_strcmp0 (property_name, "ClickType") != 0)
    {
      g_set_error (error, G_DBUS_ERROR, G_DBUS_ERROR_UNKNOWN_PROPERTY,
                   "No such property: %s", property_name);
      return FALSE;
    }

  name = g_variant_get_string (value, NULL);

  for (i = 0; i < G_N_ELEMENTS (click_type_names); i++)
    {
      if (g_strcmp0 (name, click_type_names[i]) == 0)
        {
          /* Leaving the drag type while a drag holds the button keeps
           * the drag; the next rest still releases it.
           */
          if (self->dragging)
            self->drag_from_click_type = FALSE;

          set_click_type (self, (ClickType) i);
          return TRUE;
        }
    }

  g_set_error (error, G_DBUS_ERROR, G_DBUS_ERROR_INVALID_ARGS,
               "Invalid click type '%s'; expected primary, double, drag "
               "or secondary", name);

  return FALSE;
}

static const GDBusInterfaceVTable interface_vtable =
{
  NULL,
  handle_get_property,
  handle_set_property,
  { 0 }
};

static void
bus_acquired_cb (GDBusConnection *connection,
                 const char      *name,
                 gpointer         user_data)
{
  GfA11yMouse *self;
  GError *error;

  self = GF_A11Y_MOUSE (user_data);
  error = NULL;

  self->connection = g_object_ref (connection);
  self->object_id = g_dbus_connection_register_object (connection,
                                                       MOUSE_A11Y_OBJECT_PATH,
                                                       self->node_info->interfaces[0],
                                                       &interface_vtable,
                                                       self,
                                                       NULL,
                                                       &error);

  if (error != NULL)
    {
      g_warning ("Failed to export %s: %s", MOUSE_A11Y_OBJECT_PATH,
                 error->message);
      g_error_free (error);
    }
}

static void
name_lost_cb (GDBusConnection *connection,
              const char      *name,
              gpointer         user_data)
{
  g_debug ("Lost or could not acquire the name %s", name);
}

static void
teardown_dbus (GfA11yMouse *self)
{
  if (self->bus_name_id != 0)
    {
      g_bus_unown_name (self->bus_name_id);
      self->bus_name_id = 0;
    }

  if (self->connection != NULL && self->object_id != 0)
    g_dbus_connection_unregister_object (self->connection, self->object_id);

  self->object_id = 0;
  g_clear_object (&self->connection);
  g_clear_pointer (&self->node_info, g_dbus_node_info_unref);
}

/* GObject */

static void
gf_a11y_mouse_dispose (GObject *object)
{
  GfA11yMouse *self;

  self = GF_A11Y_MOUSE (object);

  if (self->poll_id != 0)
    {
      g_source_remove (self->poll_id);
      self->poll_id = 0;
    }

  hover_stop_timer (self);

  /* Never leave a button held behind. */
  release_drag (self);

  g_clear_pointer (&self->ripple, gtk_widget_destroy);

  teardown_x (self);
  teardown_dbus (self);

  g_queue_clear_full (&self->own_events, g_free);

  g_clear_object (&self->mouse_settings);
  g_clear_object (&self->interface_settings);

  G_OBJECT_CLASS (gf_a11y_mouse_parent_class)->dispose (object);
}

static void
gf_a11y_mouse_class_init (GfA11yMouseClass *self_class)
{
  GObjectClass *object_class;

  object_class = G_OBJECT_CLASS (self_class);

  object_class->dispose = gf_a11y_mouse_dispose;
}

static void
gf_a11y_mouse_init (GfA11yMouse *self)
{
  int x;
  int y;

  g_queue_init (&self->own_events);
  self->click_type = CLICK_TYPE_PRIMARY;
  self->hover_state = HOVER_STATE_IDLE;

  self->mouse_settings = g_settings_new (A11Y_MOUSE_SCHEMA);
  self->interface_settings = g_settings_new (INTERFACE_SCHEMA);

  g_signal_connect (self->interface_settings, "changed::locate-pointer",
                    G_CALLBACK (interface_settings_changed_cb), self);

  g_signal_connect (self->mouse_settings, "changed",
                    G_CALLBACK (mouse_settings_changed_cb), self);

  if (setup_x (self))
    {
      if (query_pointer (self, &x, &y))
        {
          self->pointer_x = x;
          self->pointer_y = y;
        }

      hover_reset (self, self->pointer_x, self->pointer_y);

      /* Create the ripple window up front, so a tap only has to map it. */
      self->ripple = gf_pointer_ripple_new ();
    }
  else
    {
      teardown_x (self);
    }

  update_polling (self);

  self->node_info = g_dbus_node_info_new_for_xml (introspection_xml, NULL);
  self->bus_name_id = g_bus_own_name (G_BUS_TYPE_SESSION,
                                      MOUSE_A11Y_BUS_NAME,
                                      G_BUS_NAME_OWNER_FLAGS_NONE,
                                      bus_acquired_cb,
                                      NULL,
                                      name_lost_cb,
                                      self,
                                      NULL);
}

GfA11yMouse *
gf_a11y_mouse_new (void)
{
  return g_object_new (GF_TYPE_A11Y_MOUSE, NULL);
}

void
gf_a11y_mouse_set_locked_func (GfA11yMouse           *self,
                               GfA11yMouseLockedFunc  func,
                               gpointer               user_data)
{
  g_return_if_fail (GF_IS_A11Y_MOUSE (self));

  self->locked_func = func;
  self->locked_data = user_data;
}
