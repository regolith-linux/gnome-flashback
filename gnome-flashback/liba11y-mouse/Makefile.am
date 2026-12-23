NULL =

noinst_LTLIBRARIES = \
	liba11y-mouse.la \
	$(NULL)

liba11y_mouse_la_CPPFLAGS = \
	-DG_LOG_DOMAIN=\"a11y-mouse\" \
	-DG_LOG_USE_STRUCTURED=1 \
	-I$(top_srcdir) \
	$(AM_CPPFLAGS) \
	$(NULL)

liba11y_mouse_la_CFLAGS = \
	$(A11Y_MOUSE_CFLAGS) \
	$(WARN_CFLAGS) \
	$(AM_CFLAGS) \
	$(NULL)

liba11y_mouse_la_SOURCES = \
	gf-a11y-mouse.c \
	gf-a11y-mouse.h \
	gf-pointer-ripple.c \
	gf-pointer-ripple.h \
	$(NULL)

liba11y_mouse_la_LDFLAGS = \
	$(WARN_LDFLAGS) \
	$(AM_LDFLAGS) \
	$(NULL)

liba11y_mouse_la_LIBADD = \
	$(A11Y_MOUSE_LIBS) \
	-lm \
	$(NULL)

-include $(top_srcdir)/git.mk
