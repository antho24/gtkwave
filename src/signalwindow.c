/*
 * Copyright (c) Tony Bybell 1999-2018.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 */

#include "globals.h"
#include <config.h>
#include <gdk/gdkkeysyms.h>
#include "gtk23compat.h"
#include "currenttime.h"
#include "pixmaps.h"
#include "symbol.h"
#include "debug.h"
#include "signal_list.h"
#include "gw-wave-view.h"
#include "record.h"
#include "main.h"

/* GDK_KEY_equal defined from gtk2 2.22 onwards. */
#ifndef GDK_KEY_equal
#define GDK_KEY_equal GDK_equal
#endif
#ifndef GDK_KEY_Up
#define GDK_KEY_Up GDK_Up
#endif
#ifndef GDK_KEY_KP_Up
#define GDK_KEY_KP_Up GDK_KP_Up
#endif
#ifndef GDK_KEY_Down
#define GDK_KEY_Down GDK_Down
#endif
#ifndef GDK_KEY_KP_Down
#define GDK_KEY_KP_Down GDK_KP_Down
#endif

#undef FOCUS_DEBUG_MSGS

/*
 * complain about certain ops conflict with dnd...
 */
void dnd_error(void)
{
    status_text("Can't perform that operation when waveform drag and drop is in progress!\n");
}

/**************************************************************************/
/***  standard click routines turned on with "use_standard_clicking"=1  ***/

static gboolean mouseover_timer(gpointer dummy)
{
    (void)dummy;

    static gboolean run_once = FALSE;
    gdouble x, y;
    GdkModifierType state;
    GwTrace t_trans;

    gint xi, yi;

    if (GLOBALS->button2_debounce_flag) {
        GLOBALS->button2_debounce_flag = 0;
    }

    if (in_main_iteration())
        return (TRUE);

    if (process_finder_names_queued()) {
        if (GLOBALS->pFileChoose) {
            if (!GLOBALS->window_simplereq_c_9) {
                char *qn = process_finder_extract_queued_name();
                if (qn) {
                    int qn_len = strlen(qn);
                    const int mlen = 30;
                    if (qn_len < mlen) {
                        simplereqbox("File queued for loading", 300, qn, "OK", NULL, NULL, 1);
                    } else {
                        char *qn_2 = g_alloca(mlen + 4);
                        strcpy(qn_2, "...");
                        strcat(qn_2, qn + qn_len - mlen);
                        simplereqbox("File queued for loading", 300, qn_2, "OK", NULL, NULL, 1);
                    }
                    return (TRUE);
                }
            }
        } else {
            if (process_finder_name_integration()) {
                return (TRUE);
            }
        }
    }

    if (GLOBALS->loaded_file_type == MISSING_FILE) {
        return (TRUE);
    }

    if (run_once == FALSE) /* avoid any race conditions with the toolkit for uninitialized data */
    {
        run_once = TRUE;
        return (TRUE);
    }

    if ((!GLOBALS->signalarea) || (!gtk_widget_get_window(GLOBALS->signalarea))) {
        return (TRUE);
    }

    if (GLOBALS->mouseover_counter < 0)
        return (TRUE); /* mouseover is up in wave window so don't bother */

    WAVE_GDK_GET_POINTER(gtk_widget_get_window(GLOBALS->signalarea), &x, &y, &xi, &yi, &state);
    WAVE_GDK_GET_POINTER_COPY;

    GLOBALS->mouseover_counter = MIN(GLOBALS->mouseover_counter + 1, 10);

    GtkAllocation s_allocation;
    gtk_widget_get_allocation(GLOBALS->signalarea, &s_allocation);

    if (!((x >= 0) && (x < s_allocation.width) && (y >= 0) && (y < s_allocation.height))) {
        move_mouseover_sigs(NULL, 0, 0, GW_TIME_CONSTANT(0));
        GLOBALS->mouseover_counter = 0;
    } else if (GLOBALS->mouseover_counter >= 10) {
        GtkAllocation allocation;
        gtk_widget_get_allocation(GLOBALS->wavearea, &allocation);
        int num_traces_displayable = allocation.height / (GLOBALS->fontheight);
        int yr = GLOBALS->cached_mouseover_y;
        int i;
        GwTrace *t = NULL;

        num_traces_displayable--; /* for the time trace that is always there */

        yr -= GLOBALS->fontheight;
        if (yr < 0)
            goto bot;
        yr /= GLOBALS->fontheight; /* y now indicates the trace in question */
        if (yr > num_traces_displayable)
            goto bot;

        t = gw_signal_list_get_trace(GW_SIGNAL_LIST(GLOBALS->signalarea), 0);

        for (i = 0; i < yr; i++) {
            if (!t)
                goto bot;
            t = GiveNextTrace(t);
        }

        if (!t)
            goto bot;
        if ((t->flags & (/*TR_BLANK|*/ TR_EXCLUDE))) /* TR_BLANK removed because of transaction
                                                        handling below... */
        {
            t = NULL;
            goto bot;
        }

        if (t->flags &
            (TR_BLANK | TR_ANALOG_BLANK_STRETCH)) /* seek to real xact trace if present... */
        {
            GwTrace *tscan = t;
            int bcnt = 0;
            while ((tscan) && (tscan = GivePrevTrace(tscan))) {
                if (!(tscan->flags & (TR_BLANK | TR_ANALOG_BLANK_STRETCH))) {
                    if (tscan->flags & TR_TTRANSLATED) {
                        break; /* found it */
                    } else {
                        tscan = NULL;
                    }
                } else {
                    bcnt++; /* bcnt is number of blank traces */
                }
            }

            if ((tscan) && (tscan->vector)) {
                GwBitVector *bv = tscan->n.vec;
                do {
                    bv = bv->transaction_chain; /* correlate to blank trace */
                } while (bv && (bcnt--));
                if (bv) {
                    memcpy(&t_trans,
                           tscan,
                           sizeof(GwTrace)); /* substitute into a synthetic trace */
                    t_trans.n.vec = bv;
                    t_trans.vector = 1;

                    t_trans.name = bv->bvname;
                    if (GLOBALS->hier_max_level)
                        t_trans.name = hier_extract(t_trans.name, GLOBALS->hier_max_level);

                    t = &t_trans;
                    goto bot; /* is goto process_trace; in wavewindow.c */
                }
            }
        }

        if ((t->flags & TR_BLANK)) {
            t = NULL;
            goto bot;
        }

        if (t->flags & TR_ANALOG_BLANK_STRETCH) /* seek to real analog trace is present... */
        {
            while ((t) && (t = t->t_prev)) {
                if (!(t->flags & TR_ANALOG_BLANK_STRETCH)) {
                    if (t->flags & TR_ANALOGMASK) {
                        break; /* found it */
                    } else {
                        t = NULL;
                    }
                }
            }
        }

    bot:
        if (t) {
            // TODO: don't use sentinel value for disabled primary marker
            GwMarker *primary_marker = gw_project_get_primary_marker(GLOBALS->project);
            GwTime primary_pos =
                gw_marker_is_enabled(primary_marker) ? gw_marker_get_position(primary_marker) : -1;

            move_mouseover_sigs(t,
                                GLOBALS->cached_mouseover_x,
                                GLOBALS->cached_mouseover_y,
                                primary_pos);
        } else {
            move_mouseover_sigs(NULL, 0, 0, GW_TIME_CONSTANT(0));
        }
    }

    return (TRUE);
}

/***  standard click routines turned on with "use_standard_clicking"=1  ***/
/**************************************************************************/

/**************************************************************************/
/***  standard click routines turned on with "use_standard_clicking"=0  ***/
/***                                                                    ***/
/***                        no longer supported                         ***/
/***                                                                    ***/
/***  gtkwave click routines turned on with "use_standard_clicking"=0   ***/
/**************************************************************************/

static GtkWidget *create_signal_column(GtkWidget *signal_list)
{
    GtkAdjustment *hslider = gw_signal_list_get_hadjustment(GW_SIGNAL_LIST(signal_list));
    GtkWidget *hscroll = gtk_scrollbar_new(GTK_ORIENTATION_HORIZONTAL, hslider);

    /* takes the height of the marker bar below the waves, so that the list
       and the waves show the same rows (see signalwindow_track_marker_bar) */
    GtkWidget *spacer = gtk_drawing_area_new();

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_box_pack_start(GTK_BOX(box), signal_list, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(box), spacer, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), hscroll, FALSE, FALSE, 0);
    g_object_set_data(G_OBJECT(box), "marker-bar-spacer", spacer);

    return box;
}

GtkWidget *create_signalwindow(void)
{
    GLOBALS->signalarea = gw_signal_list_new();

    MaxSignalLength();

    g_timeout_add(100, mouseover_timer, NULL);

    GLOBALS->signalarea_values = gw_signal_list_new_values(GW_SIGNAL_LIST(GLOBALS->signalarea));

    /* the names and the values are shown in separate columns, each with its
       own horizontal scrollbar */
    GtkWidget *paned = gtk_paned_new(GTK_ORIENTATION_HORIZONTAL);
    gtk_paned_pack1(GTK_PANED(paned), create_signal_column(GLOBALS->signalarea), FALSE, TRUE);
    gtk_paned_pack2(GTK_PANED(paned), create_signal_column(GLOBALS->signalarea_values), TRUE, TRUE);

    gtk_widget_show_all(paned);

    return paned;
}

/* Keeps the spacers below the signal columns as high as MARKER_BAR and shows
   them only while it is shown.  Otherwise the waves are shorter than the
   signal list, which scrolls by its own height, and its last rows have no
   visible waves.  */
void signalwindow_track_marker_bar(GtkWidget *marker_bar)
{
    if (GLOBALS->signalwindow == NULL || !GTK_IS_PANED(GLOBALS->signalwindow)) {
        return;
    }

    GtkSizeGroup *size_group = gtk_size_group_new(GTK_SIZE_GROUP_VERTICAL);
    gtk_size_group_add_widget(size_group, marker_bar);

    GtkWidget *columns[] = {gtk_paned_get_child1(GTK_PANED(GLOBALS->signalwindow)),
                            gtk_paned_get_child2(GTK_PANED(GLOBALS->signalwindow))};
    for (gsize i = 0; i < G_N_ELEMENTS(columns); i++) {
        GtkWidget *spacer = g_object_get_data(G_OBJECT(columns[i]), "marker-bar-spacer");
        gtk_size_group_add_widget(size_group, spacer);
        g_object_bind_property(marker_bar, "visible", spacer, "visible", G_BINDING_SYNC_CREATE);
    }

    g_object_unref(size_group); /* kept alive by its widgets */
}

/* Sets the width of the name column, the value column gets the rest.  */
void signalwindow_set_name_column_width(int width)
{
    if (GLOBALS->signalwindow != NULL && GTK_IS_PANED(GLOBALS->signalwindow)) {
        gtk_paned_set_position(GTK_PANED(GLOBALS->signalwindow), width);
    }
}

void redraw_signals_and_waves(void)
{
    if (!GLOBALS->signalarea || !GLOBALS->wavewindow) {
        return;
    }

    record_traces_refresh();
    UpdateTracesVisible();

    MaxSignalLength();
    gw_signal_list_force_redraw(GW_SIGNAL_LIST(GLOBALS->signalarea));
    gw_wave_view_force_redraw(GW_WAVE_VIEW(GLOBALS->wavearea));
}
