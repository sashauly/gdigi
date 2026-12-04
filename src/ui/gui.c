/*
 *  Copyright (c) 2009-2011 Tomasz Moń <desowin@gmail.com>
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; under version 3 of the License.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <http://www.gnu.org/licenses>.
 */

#include <gtk/gtk.h>
#include <glib-object.h>
#include <string.h>
#include "gdigi.h"
#include "gui.h"
#include "effects.h"
#include "preset.h"
#include "gtkknob.h"
#ifdef __APPLE__
#include <objc/objc.h>
#include <objc/runtime.h>
#include <objc/message.h>
#endif
#include "images/gdigi_icon.h"
#include "gdigi_xml.h"
#include "gdigi_preset_xml.h"
#include "controller.h"
#include "layout.h"

/*
 * Deprecation notes for this file:
 *
 * - GtkStock was deprecated in GTK 3.10: GTK_STOCK_* button labels and
 *   action icons have been replaced with literal labels. The visual stock
 *   icons and translations are intentionally deferred; see the TODO next to
 *   the action table below.
 * - GtkUIManager/GtkActionGroup/GtkAction are deprecated in GTK 3.10 and are
 *   still used here. Warnings are suppressed locally until the menu code is
 *   migrated to GAction/GMenuModel.
 * - gdk_pixbuf_new_from_inline() is deprecated; the icon is still compiled
 *   into the binary as inline C data and warnings are suppressed locally.
 *
 * These are compatibility shims, not final API choices. Search for
 * TODO(deprecation) before removing the suppressions.
 */

typedef struct {
    GObject *widget;

    /* used for combo boxes, if widget isn't combo box, then both value and x are -1 */
    gint value;           /**< effect type value */
    gint x;               /**< combo box item number */
} WidgetTreeElem;

#ifndef DOXYGEN_SHOULD_SKIP_THIS
static GtkKnobAnim *knob_anim = NULL; /* animation used by knobs */
#endif /* DOXYGEN_SHOULD_SKIP_THIS */
static GTree *widget_tree = NULL;     /**< this tree contains lists containing WidgetTreeElem data elements */
static gboolean allow_send = FALSE;   /**< if FALSE GUI parameter changes won't be sent to device */
static GdigiController *app_controller;
static GtkWidget *main_window, *editor_parent, *effect_notebook, *preset_tree;
static GtkTreeStore *preset_store;
static const Device *view_device;
static GPtrArray *editor_data;
static void gui_rebuild_editor(void);
static void gui_render_state(void);
static void gui_view_event(GdigiController *, const GdigiEvent *, void *);


/**
 *  \param parent transient parent, or NULL for none
 *  \param message error description
 *
 *  Shows error message dialog.
 **/
void show_error_message(GtkWidget *parent, const char *message)
{
    g_return_if_fail(message != NULL);

    GtkWidget *msg = gtk_message_dialog_new(GTK_WINDOW(parent),
                                            GTK_DIALOG_MODAL,
                                            GTK_MESSAGE_ERROR,
                                            GTK_BUTTONS_OK,
                                            "%s", message);

    (void)gtk_dialog_run(GTK_DIALOG(msg));
    gtk_widget_destroy(msg);
}

/**
 *  \param value value to examine
 *  \param values EffectValues to check value against
 *
 *  Examines whether value fits inside values range for given EffectValues.
 *
 *  \return TRUE is value fits inside range, otherwise FALSE.
 **/
static gboolean check_value_range(gint value, const EffectValues *values)
{
    if (((gint) values->min <= value) && (value <= (gint) values->max))
        return TRUE;
    else
        return FALSE;
}

/**
 *  \param spin a GtkSpinButton
 *  \param new_val return value for valid input
 *  \param values signal user data, EffectValues for this parameter
 *
 *  Custom GtkSpinButton "input" handler for EffectValues with non plain type.
 *
 *  \return TRUE if new_val was set, otherwise FALSE.
 **/
static gboolean custom_value_input_cb(GtkSpinButton *spin, gdouble *new_val, const EffectValues *values)
{
    gchar *text = g_strdup(gtk_entry_get_text(GTK_ENTRY(spin)));
    gchar *err = NULL;
    gdouble value;

    for (;;) {
        if (values->type & VALUE_TYPE_LABEL) {
            /** search labels for value */
            gint n;
            for (n = 0; values->labels[n] != NULL; n++) {
                if (g_strcmp0(values->labels[n], text) == 0) {
                    /* Value found */
                    *new_val = values->min + (gdouble)n;
                    g_free(text);
                    return TRUE;
                }
            }

            /* Value not found */
            if (values->type & VALUE_TYPE_EXTRA) {
                values = values->extra;
                continue;
            } else {
                g_free(text);
                return FALSE;
            }
        }

        if (values->type & VALUE_TYPE_SUFFIX) {
            /* remove suffix from entry text */
            gchar *tmp;

            tmp = strstr(text, values->suffix);
            if (tmp != NULL) {
                gchar *temp = g_strndup(text, tmp - text);
                g_free(text);
                text = temp;
            }
        }

        g_strstrip(text);

        value = g_strtod(text, &err);
        if (*err) {
            if (values->type & VALUE_TYPE_EXTRA) {
                values = values->extra;
                continue;
            } else {
                g_free(text);
                return FALSE;
            }
        }

        if (values->type & VALUE_TYPE_STEP) {
            value /= values->step;
        }

        if (values->type & VALUE_TYPE_OFFSET) {
            value -= values->offset;
        }

        if (check_value_range((gint) value, values) == FALSE) {
            if (values->type & VALUE_TYPE_EXTRA) {
                values = values->extra;
                continue;
            } else {
                g_free(text);
                return FALSE;
            }
        }

        *new_val = value;

        g_free(text);

        return TRUE;
    }
}

/**
 *  \param spin a GtkSpinButton
 *  \param values signal user data, EffectValues for this parameter
 *
 *  Custom GtkSpinButton "output" handler for EffectValues with non plain type.
 *
 *  \return TRUE if text was set, otherwise FALSE.
 **/
static gboolean custom_value_output_cb(GtkSpinButton *spin, const EffectValues *values)
{
    GtkAdjustment *adj;
    gchar *text;
    gdouble value;

    adj = gtk_spin_button_get_adjustment(spin);
    value = gtk_adjustment_get_value(adj);

    while (check_value_range(value, values) == FALSE) {
        if (values->type & VALUE_TYPE_EXTRA) {
            values = values->extra;
        } else {
            g_warning("custom_value_output_cb called with out of bounds value");
            return FALSE;
        }
    }

    if (values->type & VALUE_TYPE_LABEL) {
        gtk_entry_set_text(GTK_ENTRY(spin), values->labels[(gint) value - (gint) values->min]);
        return TRUE;
    }

    if (values->type & VALUE_TYPE_OFFSET) {
        value += (gdouble) values->offset;
    }

    if (values->type & VALUE_TYPE_STEP) {
        value *= values->step;
    }

    if (values->type & VALUE_TYPE_DECIMAL) {
        text = g_strdup_printf("%.*f", values->decimal, value);
    } else {
        text = g_strdup_printf("%d", (gint) value);
    }

    if (values->type & VALUE_TYPE_SUFFIX) {
        gchar *tmp;
        tmp = g_strdup_printf("%s %s", text, values->suffix);
        g_free(text);
        text = tmp;
    }

    gtk_entry_set_text(GTK_ENTRY(spin), text);
    g_free(text);

    return TRUE;
}

/**
 *  \param adj the object which emitted the signal
 *  \param setting setting controlled by adj
 *
 *  Sets effect value.
 **/
void value_changed_option_cb(GtkAdjustment *adj, const EffectSettings *setting)
{
    g_return_if_fail(setting != NULL);

    if (allow_send) {
        gdouble val;
        g_object_get(G_OBJECT(adj), "value", &val, NULL);
        controller_set_parameter(app_controller, setting->id, setting->position, (gint)val);
    }
}

/**
 *  \param button the object which emitted the signal
 *  \param effect effect controlled by button
 *
 *  Turns effect on/off basing on state of button.
 **/
void toggled_cb(GtkToggleButton *button, const Effect *effect)
{
    g_return_if_fail(effect != NULL);

    if (allow_send) {
        guint val = gtk_toggle_button_get_active(button);
        controller_set_parameter(app_controller, effect->id, effect->position, val);
    }
}

/**
 *  \param widget GObject to add to widget tree
 *  \param id object controlled ID
 *  \param position object controlled position
 *  \param value effect value type (if widget is GtkComboBox, otherwise -1)
 *  \param x combo box item number (if widget is GtkComboBox, otherwise -1)
 *
 *  Adds widget to widget tree.
 **/
static WidgetTreeElem *widget_tree_add(GObject *widget, gint id, gint position, gint value, gint x)
{
    GList *list;
    WidgetTreeElem *el;
    gpointer key;

    el = g_slice_new(WidgetTreeElem);
    el->widget = widget;
    el->value = value;
    el->x = x;

    key = GINT_TO_POINTER((position << 16) | id);

    list = g_tree_lookup(widget_tree, key);

    if (list == NULL) {
        list = g_list_append(list, el);
        g_tree_insert(widget_tree, key, list);
    } else {
        list = g_list_append(list, el);

        /* replace the list pointer */
        g_tree_steal(widget_tree, key);
        g_tree_insert(widget_tree, key, list);
    }

    return el;
}

/**
 *  \param el widget tree element
 *  \param param parameter to set
 *
 *  Sets widget tree element value to param value.
 **/
static void apply_widget_setting(WidgetTreeElem *el, const SettingParam *param)
{
    if (el->value == -1) {
        if (GTK_IS_TOGGLE_BUTTON(el->widget))
            gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(el->widget), (param->value == 0) ? FALSE : TRUE);
        else if (GTK_IS_ADJUSTMENT(el->widget))
            gtk_adjustment_set_value(GTK_ADJUSTMENT(el->widget), (gdouble)param->value);
    } else { /* combo box */
        if (el->value == param->value) {
            gtk_combo_box_set_active(GTK_COMBO_BOX(el->widget), el->x);
        }
    }
}

/**
 *  \param param SettingParam to apply to GUI
 *
 *  Applies SettingParam to GUI
 **/
void apply_setting_param_to_gui(const SettingParam *param)
{
    gpointer key;
    g_return_if_fail(param != NULL);

    gboolean previous = allow_send;
    allow_send = FALSE;
    key = GINT_TO_POINTER((param->position << 16) | param->id);
    GList *list = g_tree_lookup(widget_tree, key);
    g_list_foreach(list, (GFunc)apply_widget_setting, (gpointer)param);
    allow_send = previous;
}

/**
 *  \param preset preset to sync
 *
 *  Synces GUI with preset.
 **/
static void apply_preset_to_gui(const Preset *preset)
{
    size_t i;
    gboolean previous = allow_send;
    allow_send = FALSE;
    for (i = 0; i < gdigi_preset_parameter_count(preset); ++i)
        apply_setting_param_to_gui(gdigi_preset_parameter(preset, i));
    allow_send = previous;
}

static void gui_render_state(void)
{
    const GdigiSession *session = controller_session(app_controller);
    if (!widget_tree) return;
    apply_preset_to_gui(gdigi_session_current(session));
    apply_preset_to_gui(gdigi_session_globals(session));
}

/**
 *  \param settings effect parameters
 *  \param amt amount of effect parameters
 *  \param widget_table hash table matching settings pointer with created grid (may be NULL)
 *
 *  Creates knobs that allow user to set effect parameters.
 *
 *  \return GtkGrid containing necessary widgets to set effect parameters.
 **/
GtkWidget *create_grid(const EffectSettings *settings, gint amt, GHashTable *widget_table)
{
    GtkWidget *grid, *label, *widget, *knob;
    GtkAdjustment *adj;
    int x;

    if (widget_table != NULL) {
        grid = g_hash_table_lookup(widget_table, settings);
        if (grid != NULL)
            return grid;
    }

    grid = gtk_grid_new();
    gtk_grid_set_row_spacing(GTK_GRID(grid), 2);
    gtk_grid_set_column_spacing(GTK_GRID(grid), 2);

    for (x = 0; x<amt; x++) {
        gdouble min, max;
        gboolean custom;

        get_values_info(settings[x].values, &min, &max, &custom);

        label = gtk_label_new(settings[x].label);
        adj = gtk_adjustment_new(0.0, min, max,
                                 1.0,  /* step increment */
                                 MAX((max / 100), 5.0), /* page increment */
                                 0.0);
        knob = gtk_knob_new(GTK_ADJUSTMENT(adj), knob_anim);

        widget = gtk_spin_button_new(GTK_ADJUSTMENT(adj), 1.0, 0);
        gtk_spin_button_set_numeric(GTK_SPIN_BUTTON(widget), FALSE);
        gtk_spin_button_set_update_policy(GTK_SPIN_BUTTON(widget), GTK_UPDATE_IF_VALID);

        if (custom == TRUE) {
            g_signal_connect(G_OBJECT(widget), "input", G_CALLBACK(custom_value_input_cb), (gpointer)settings[x].values);
            g_signal_connect(G_OBJECT(widget), "output", G_CALLBACK(custom_value_output_cb), (gpointer)settings[x].values);
        }

        widget_tree_add(G_OBJECT(adj), settings[x].id,
                        settings[x].position, -1, -1);

        if (settings[x].position == EXP_POSITION) {
            /* Tag the adj so we can free it when we free the modifier group. */
            g_object_set_data(G_OBJECT(adj), "exp", GINT_TO_POINTER(1));
        }

        gtk_grid_attach(GTK_GRID(grid), label, 0, x, 1, 1);
        gtk_grid_attach(GTK_GRID(grid), knob, 1, x, 1, 1);
        gtk_grid_attach(GTK_GRID(grid), widget, 2, x, 1, 1);

        g_signal_connect(G_OBJECT(adj), "value-changed", G_CALLBACK(value_changed_option_cb), (gpointer)&settings[x]);

        if (widget_table != NULL) {
            g_hash_table_insert(widget_table, (gpointer)settings, grid);
        }
    }

    return grid;
}

/**
 *  \param effect Effect that can be turned on/off
 *
 *  Creates toggle button that allow user to turn effect on/off.
 *
 *  \return GtkToggleButton
 **/
GtkWidget *create_on_off_button(const Effect *effect)
{
    GtkWidget *button;
    if (effect->label == NULL)
        button = gtk_check_button_new();
    else
        button = gtk_check_button_new_with_label(effect->label);
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(button), FALSE);
    g_signal_connect(G_OBJECT(button), "toggled", G_CALLBACK(toggled_cb), (gpointer)effect);
    widget_tree_add(G_OBJECT(button), effect->id, effect->position, -1, -1);
    return button;
}

typedef struct {
    gint type;             /**< effect group type (value) */
    gint id;               /**< option ID */
    gint position;         /**< position */
    GtkWidget *child;      /**< child widget */
} EffectSettingsGroup;

/**
 *  \param group group to be freed
 *
 *  Frees all memory used by group
 **/
void effect_settings_group_free(EffectSettingsGroup *group)
{
    if (group->child != NULL) {
        /* destroy widget without parent */
        if (gtk_widget_get_parent(group->child) == NULL) {
            gtk_widget_destroy(group->child);
        }

        g_object_unref(group->child);
    }

    g_slice_free(EffectSettingsGroup, group);
}

/**
 *  \param widget the object which emitted the signal
 *  \param data user data (unused, can be anything)
 *
 *  Switches effect type and shows widgets allowing to set selected effect type parameters.
 **/
void combo_box_changed_cb(GtkComboBox *widget, gpointer data)
{
    GtkWidget *child;
    GtkWidget *vbox;
    EffectSettingsGroup *settings = NULL;
    gchar *name = NULL;
    gint x;

    g_object_get(G_OBJECT(widget), "active", &x, NULL);

    vbox = g_object_get_data(G_OBJECT(widget), "vbox");

    if (x != -1) {
        GtkWidget *new_child = NULL;

        name = g_strdup_printf("SettingsGroup%d", x);
        settings = g_object_get_data(G_OBJECT(widget), name);
        g_free(name);

        child = g_object_get_data(G_OBJECT(widget), "active_child");
        if (settings != NULL)
        {
            if (allow_send)
                controller_set_parameter(app_controller, settings->id, settings->position, settings->type);

            if (child == settings->child) {
                return;
            }
        }

        if (child != NULL) {
            gtk_container_remove(GTK_CONTAINER(gtk_widget_get_parent(gtk_widget_get_parent(vbox))), child);
        }

        if (settings != NULL && settings->child != NULL) {
            gtk_container_add(GTK_CONTAINER(gtk_widget_get_parent(gtk_widget_get_parent(vbox))), settings->child);
            gtk_widget_show_all(gtk_widget_get_parent(gtk_widget_get_parent(vbox)));
            new_child = settings->child;
        }

        g_object_set_data(G_OBJECT(widget), "active_child", new_child);
    }
}

/**
 *  \param group Effect type groups
 *  \param amt amount of effect groups
 *  \param id ID to set effect type
 *  \param position position
 *
 *  Creates widget allowing user to choose effect type.
 *
 *  \return widget that allow user to set effect type.
 **/
GtkWidget *create_widget_container(const EffectGroup *group, gint amt, gint id, gint position)
{
    GtkWidget *vbox;
    GtkWidget *widget;
    GtkWidget *combo_box = NULL;
    GHashTable *widget_table;
    EffectSettingsGroup *settings = NULL;
    gchar *name = NULL;
    gint x;
    gint cmbox_no = -1;

    const GdigiSession *session = controller_session(app_controller);
    size_t assignments = gdigi_session_assignment_count(session);
    if (assignments && ((position == EXP_POSITION && id == EXP_TYPE) ||
        ((position == LFO1_POSITION || position == LFO2_POSITION) && id == LFO_TYPE))) {
        size_t fixed = 0, i;
        EffectGroup *dynamic;
        EffectSettings *parameters;
        for (x = 0; x < amt; ++x) if (!group[x].label) ++fixed;
        dynamic = g_new0(EffectGroup, fixed + assignments);
        parameters = g_new0(EffectSettings, assignments * 2);
        g_ptr_array_add(editor_data, dynamic);
        g_ptr_array_add(editor_data, parameters);
        fixed = 0;
        for (x = 0; x < amt; ++x) if (!group[x].label) dynamic[fixed++] = group[x];
        for (i = 0; i < assignments; ++i) {
            const GdigiParameterKey *key = gdigi_session_assignment(session, i);
            const EffectValues *values = NULL;
            const char *label = gdigi_modifier_label(key->id, key->position, &values);
            if (!label) {
                char *unknown = g_strdup_printf("Parameter %u:%u", key->position, key->id);
                g_ptr_array_add(editor_data, unknown);
                label = unknown;
            }
            dynamic[fixed+i].type = ((unsigned int)key->position << 16) | key->id;
            dynamic[fixed+i].label = label;
            if (position == EXP_POSITION && values) {
                parameters[i*2] = (EffectSettings){"Min", EXP_MIN, EXP_POSITION, values};
                parameters[i*2+1] = (EffectSettings){"Max", EXP_MAX, EXP_POSITION, values};
                dynamic[fixed+i].settings = &parameters[i*2];
                dynamic[fixed+i].settings_amt = 2;
            }
        }
        group = dynamic;
        amt = (gint)(fixed + assignments);
    }

    vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);

    widget_table = g_hash_table_new(g_direct_hash, g_direct_equal);

    for (x = 0; x<amt; x++) {
        if (group[x].label) {
            if (combo_box == NULL) {
                combo_box = gtk_combo_box_text_new();
                gtk_box_pack_end(GTK_BOX(vbox), combo_box, FALSE, TRUE, 0);
                g_signal_connect(G_OBJECT(combo_box), "changed", G_CALLBACK(combo_box_changed_cb), NULL);
                g_object_set_data(G_OBJECT(combo_box), "vbox", vbox);
            }

            gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(combo_box), group[x].label);
            cmbox_no++;

            if ((group[x].settings != NULL) && (group[x].settings_amt > 0)) {
                /*
                 * Create a grid for each combo box entry to contain per
                 * combo box entry settings.
                 */
                widget = create_grid(group[x].settings,
                                     group[x].settings_amt,
                                     widget_table);
                g_object_ref_sink(widget);
            } else {
                widget = NULL;
            }

            settings = g_slice_new(EffectSettingsGroup);
            settings->id = id;
            settings->type = group[x].type;
            settings->position = position;
            settings->child = widget;

            widget_tree_add(G_OBJECT(combo_box), id, position, group[x].type, cmbox_no);

            name = g_strdup_printf("SettingsGroup%d", cmbox_no);
            g_object_set_data_full(G_OBJECT(combo_box),
                                   name, settings,
                                   ((GDestroyNotify)effect_settings_group_free));
            g_free(name);
        } else {
            if ((group[x].settings != NULL) && (group[x].settings_amt > 0)) {
                widget = create_grid(group[x].settings,
                                     group[x].settings_amt,
                                     widget_table);
                gtk_box_pack_end(GTK_BOX(vbox), widget, FALSE, TRUE, 0);
            }
        }
    }

    g_hash_table_destroy(widget_table);

    return vbox;
}

/**
 *  \param widgets Effect descriptions
 *  \param amt amount of effect descriptions
 *  \param label frame label (can be NULL)
 *
 *  Creates frame (with optional label) containing widgets allowing user to set effect options.
 *
 *  \return widget that allow user to set effect options.
 **/
GtkWidget *create_vbox(const Effect *widgets, gint amt, const char *label)
{
    GtkWidget *vbox;
    GtkWidget *widget;
    GtkWidget *grid;
    GtkWidget *container;
    GtkWidget *frame;
    int x;
    int y;

    frame = gtk_frame_new(label);

    vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);

    grid = gtk_grid_new();
    gtk_grid_set_column_spacing(GTK_GRID(grid), 2);

    for (x = 0; x<amt; x++) {
        if ((widgets[x].id != -1) && (widgets[x].position != -1)) {

            widget = create_on_off_button(&widgets[x]);
            gtk_grid_attach(GTK_GRID(grid), widget, 0, x, 1, 1);

            if (widgets[x].label)
                y = 1;
            else
                y = 0;

        } else if (widgets[x].label) {

            widget = gtk_label_new(widgets[x].label);
            gtk_grid_attach(GTK_GRID(grid), widget, 0, x, 1, 1);
            y = 0;

        } else {

            /* Default to 1 */
            if (x == 0)
                y = 1;
        }

        container = create_widget_container(widgets[x].group,
                                            widgets[x].group_amt,
                                            widgets[x].type,
                                            widgets[x].position);

        gtk_grid_attach(GTK_GRID(grid), container, 1-y, x+y, 1, 1);
    }
    
    gtk_box_pack_start(GTK_BOX(vbox), grid, FALSE, FALSE, 2);
    gtk_container_add(GTK_CONTAINER(frame), vbox);

    return frame;
}

enum {
  PRESET_NAME_COLUMN = 0,
  PRESET_NUMBER_COLUMN,
  PRESET_BANK_COLUMN,
  NUM_COLUMNS
};

/**
 *  \param treeview the object which emitted the signal
 *  \param path the GtkTreePath for the activated row
 *  \param column the GtkTreeViewColumn in which the activation occurred
 *  \param model model holding preset names
 *
 *  Sets active device preset to preset selected by user.
 **/
void row_activate_cb(GtkTreeView *treeview, GtkTreePath *path, GtkTreeViewColumn *column, GtkTreeModel *model) {
    GtkTreeIter iter;
    gint id;
    gint bank;

    gtk_tree_model_get_iter(model, &iter, path);
    gtk_tree_model_get(model, &iter, PRESET_NUMBER_COLUMN, &id, PRESET_BANK_COLUMN, &bank, -1);

    if ((bank != -1) && (id != -1)) {
        controller_select_preset(app_controller, bank, id);
    }
}

/**
 *  \param model model to fill
 *  \param bank preset bank
 *  \param name preset bank description visible to user
 *
 *  Appends to model preset names found in device preset bank.
 **/
static void fill_store_with_presets(GtkTreeStore *model, guint bank, const char *name)
{
    GtkTreeIter iter, child_iter;
    const GdigiSession *session = controller_session(app_controller);
    size_t i;
    gtk_tree_store_append(model, &iter, NULL);
    gtk_tree_store_set(model, &iter, PRESET_NAME_COLUMN, name,
                       PRESET_NUMBER_COLUMN, -1, PRESET_BANK_COLUMN, -1, -1);
    for (i = 0; i < gdigi_session_name_count(session, bank); ++i) {
        gchar *title = g_strdup_printf("%zu - %s", i+1, gdigi_session_name(session, bank, i));
        gtk_tree_store_append(model, &child_iter, &iter);
        gtk_tree_store_set(model, &child_iter, PRESET_NAME_COLUMN, title,
                           PRESET_NUMBER_COLUMN, (int)i, PRESET_BANK_COLUMN, bank, -1);
        g_free(title);
    }
}

/**
 *  \param model model to fill
 *
 *  Fills model with preset names found on device.
 **/
static void fill_store(GtkTreeStore *model)
{
    const Device *device = g_object_get_data(G_OBJECT(model), "device");

    g_return_if_fail(device != NULL);

    gint i;
    for (i=0; i<device->n_banks; i++)
        fill_store_with_presets(model,
                                device->banks[i].bank,
                                device->banks[i].name);
}

/**
 *  \param device device information
 *
 *  Creates treeview showing list of presets available on device.
 *
 *  \return treeview containing all preset names found on device.
 **/
GtkWidget *create_preset_tree(const Device *device)
{
    GtkWidget *treeview;
    GtkTreeStore *store;
    GtkCellRenderer *renderer;

    store = gtk_tree_store_new(NUM_COLUMNS, G_TYPE_STRING, G_TYPE_INT, G_TYPE_INT);
    g_object_set_data(G_OBJECT(store), "device", (gpointer)device);
    preset_store = store;
    fill_store(store);

    treeview = gtk_tree_view_new_with_model(GTK_TREE_MODEL(store));
    g_object_unref(store);

    renderer = gtk_cell_renderer_text_new();
    gtk_tree_view_insert_column_with_attributes(GTK_TREE_VIEW(treeview),
                                                -1, "Preset name",
                                                renderer, "text",
                                                PRESET_NAME_COLUMN, NULL);

    g_object_set(G_OBJECT(treeview), "headers-visible", FALSE, NULL);
    g_signal_connect(G_OBJECT(treeview), "realize", G_CALLBACK(gtk_tree_view_expand_all), NULL);
    g_signal_connect(G_OBJECT(treeview), "row-activated", G_CALLBACK(row_activate_cb), GTK_TREE_MODEL(store));

    return treeview;
}

/**
 *  \param window application toplevel window
 *  \param default_name default preset name
 *
 *  Shows window allowing user to store current edit buffer.
 **/
static void show_store_preset_window(GtkWidget *window, const char *default_name)
{
    GtkWidget *dialog, *cmbox, *entry, *grid, *label, *vbox;
    const GdigiSession *session = controller_session(app_controller);
    size_t x;

    if (!gdigi_session_connected(session) || !gdigi_session_name_count(session, PRESETS_USER)) {
        show_error_message(window, "Connect a pedal and wait for its preset list before storing.");
        return;
    }
    dialog = gtk_dialog_new_with_buttons("Store preset",
                                         GTK_WINDOW(window),
                                         GTK_DIALOG_DESTROY_WITH_PARENT,
                                         "_Cancel", GTK_RESPONSE_CANCEL,
                                         "_OK", GTK_RESPONSE_ACCEPT,
                                         NULL);

    vbox = gtk_dialog_get_content_area(GTK_DIALOG(dialog));

    grid = gtk_grid_new();
    gtk_container_add(GTK_CONTAINER(vbox), grid);

    cmbox = gtk_combo_box_text_new();
    for (x = 0; x < gdigi_session_name_count(session, PRESETS_USER); ++x) {
        gchar *title = g_strdup_printf("%zu - %s", x+1, gdigi_session_name(session, PRESETS_USER, x));
        gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(cmbox), NULL, title);
        g_free(title);
    }
    gtk_combo_box_set_active(GTK_COMBO_BOX(cmbox), 0);
    gtk_grid_attach(GTK_GRID(grid), cmbox, 1, 0, 1, 1);

    entry = gtk_entry_new();
    if (default_name != NULL)
        gtk_entry_set_text(GTK_ENTRY(entry), default_name);
    gtk_grid_attach(GTK_GRID(grid), entry, 1, 1, 1, 1);

    label = gtk_label_new("Preset slot:");
    gtk_grid_attach(GTK_GRID(grid), label, 0, 0, 1, 1);

    label = gtk_label_new("Preset name:");
    gtk_grid_attach(GTK_GRID(grid), label, 0, 1, 1, 1);

    gtk_widget_show_all(vbox);
    if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT) {
        gint number = gtk_combo_box_get_active(GTK_COMBO_BOX(cmbox));
        if (number != -1) {
            controller_store_preset(app_controller, number, gtk_entry_get_text(GTK_ENTRY(entry)));
        }
    }

    gtk_widget_destroy(dialog);
}

/**
 *  \param action the object which emitted the signal
 *
 *  Shows store preset window.
 **/
static void action_store_cb(GtkAction *action)
{
    GtkWidget *window = g_object_get_data(G_OBJECT(action), "window");
    show_store_preset_window(window, NULL);
}

/**
 *  \param action the object which emitted the signal
 *
 *  Shows about dialog.
 **/
static void action_show_about_dialog_cb(GtkAction *action)
{
    static const gchar * const authors[] = {
        "Tomasz Moń <desowin@gmail.com>",
        "Stephen Rigler <riglersc@gmail.com>",
        "Jaco Kroon <jaco@kroon.co.za>",
        "Rafael Moreno <laocanfei@yahoo.com>",
        "Andrew Shadura <bugzilla@tut.by>",
        "Andreas Karajannis <aakara13@googlemail.com>",
        "Miklos Aubert <miklos.aubert@gmail.com>",
        "Jonathan A. Tice <jonandtice@gmail.com>",
        "John Hammen <jhammen@gmail.com>",
        "Ahmed Toulan <thelinuxer@gmail.com>",
        "Tim LaBerge <tlaberge@visi.com>",
        "Mauro Carvalho Chehab <maurochehab@gmail.com>",
        NULL
    };

    static const gchar * const artists[] = {
        "Islam Alwazery <wazery@ubuntu.com>",
        NULL
    };

    static const gchar copyright[] = "Copyright \xc2\xa9 2009-2013 Tomasz Moń";
    static const gchar website[] = "http://desowin.org/gdigi/";
    static const gchar version[] = "0.4.0";

    GtkWidget *window = g_object_get_data(G_OBJECT(action), "window");

    gtk_show_about_dialog(GTK_WINDOW(window),
                          "authors", authors,
                          "artists", artists,
                          "copyright", copyright,
                          "website", website,
                          "license-type", GTK_LICENSE_GPL_3_0,
                          "wrap-license", TRUE,
                          "program-name", "gdigi",
                          "version", version,
                          NULL);
}



/**
 *  \param action the object which emitted the signal
 *
 *  Shows file chooser dialog.
 *  If user opens valid preset file, the preset gets applied to edit buffer and store preset window is shown.
 **/
static void action_open_preset_cb(GtkAction *action)
{
    GtkWidget *window = g_object_get_data(G_OBJECT(action), "window");
    GtkWidget *dialog = gtk_file_chooser_dialog_new("Open Preset", GTK_WINDOW(window),
        GTK_FILE_CHOOSER_ACTION_OPEN, "_Cancel", GTK_RESPONSE_CANCEL, "_Open", GTK_RESPONSE_ACCEPT, NULL);
    size_t i;
    GtkFileFilter *all = gtk_file_filter_new();
    gtk_file_filter_set_name(all, "All Supported Types");
    gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(dialog), all);
    for (i = 0; i < gdigi_n_supported_devices(); ++i) {
        const Device *device = gdigi_supported_device(i);
        const GdigiPresetFormat *format = gdigi_preset_format(device->product_id);
        GtkFileFilter *filter = gtk_file_filter_new();
        gtk_file_filter_set_name(filter, device->name);
        gtk_file_filter_add_pattern(filter, format->pattern);
        gtk_file_filter_add_pattern(all, format->pattern);
        gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(dialog), filter);
    }
    if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT) {
        char *filename = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dialog));
        Preset *preset = NULL;
        uint8_t product;
        GdigiError error = {0};
        GdigiStatus status = gdigi_preset_read_xml(filename, &preset, &product, &error);
        if (status == GDIGI_OK) {
            const GdigiSession *session = controller_session(app_controller);
            if (gdigi_session_connected(session) && product != gdigi_session_device(session)->product_id) {
                status = GDIGI_UNSUPPORTED;
                g_strlcpy(error.message, "This preset belongs to a different pedal model.", sizeof(error.message));
            } else if (!gdigi_session_connected(session)) {
                for (i = 0; i < gdigi_n_supported_devices(); ++i)
                    if (gdigi_supported_device(i)->product_id == product)
                        status = controller_use_profile(app_controller, gdigi_supported_device(i));
            }
            if (status == GDIGI_OK) status = controller_apply_preset(app_controller, preset);
            gtk_widget_hide(dialog);
            if (status == GDIGI_OK && gdigi_session_connected(session))
                show_store_preset_window(window, gdigi_preset_name(preset));
        }
        if (status != GDIGI_OK) show_error_message(window, error.message[0] ? error.message : gdigi_status_string(status));
        gdigi_preset_free(preset);
        g_free(filename);
    }
    gtk_widget_destroy(dialog);
}

/**
 *  \param action the object which emitted the signal
 *
 *  Shows file chooser dialog.
 *  If the user chooses a file, the preset in the edit buffer is
 *  written out in XML format.
 **/
static void action_save_preset_cb(GtkAction *action)
{
    GtkWidget *window = g_object_get_data(G_OBJECT(action), "window");
    GtkWidget *dialog = gtk_file_chooser_dialog_new("Save Preset", GTK_WINDOW(window),
        GTK_FILE_CHOOSER_ACTION_SAVE, "_Cancel", GTK_RESPONSE_CANCEL, "_Save", GTK_RESPONSE_ACCEPT, NULL);
    gtk_file_chooser_set_do_overwrite_confirmation(GTK_FILE_CHOOSER(dialog), TRUE);
    if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT) {
        char *filename = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dialog));
        const GdigiSession *session = controller_session(app_controller);
        const GdigiPresetFormat *format = gdigi_preset_format(gdigi_session_device(session)->product_id);
        GdigiError error = {0};
        if (filename && format) {
            char *path = g_str_has_suffix(filename, format->pattern+1) ? g_strdup(filename)
                : g_strdup_printf("%s%s", filename, format->pattern+1);
            if (gdigi_preset_write_xml(gdigi_session_current(session), format->product, path, &error) != GDIGI_OK)
                show_error_message(window, error.message);
            g_free(path);
        }
        g_free(filename);
    }
    gtk_widget_destroy(dialog);
}

/**
 *  \param list widget tree list to be freed
 *
 *  Frees all memory used by widget tree list.
 */
static void widget_tree_elem_free(GList *list)
{
    GList *iter;
    for (iter = list; iter; iter = iter->next) {
        g_slice_free(WidgetTreeElem, iter->data);
    }
    g_list_free(list);
}

/**
 *  \param action the object which emitted the signal
 *
 *  Destroys action object "window" data, then stops gtk main loop.
 **/
static void action_quit_cb(GtkAction *action)
{
    GtkWidget *window = g_object_get_data(G_OBJECT(action), "window");

    (void)window;
    gtk_main_quit();
}

#ifndef DOXYGEN_SHOULD_SKIP_THIS

/* TODO(deprecation): these labels replaced GTK_STOCK_* entries because
 * GtkStock is deprecated in GTK 3.10. Restore stock icons/translations or
 * migrate the actions to GAction/GMenuModel with explicit icons. */
static GtkActionEntry entries[] = {
    {"File", NULL, "_File"},
    {"Quit", NULL, "_Quit", "<control>Q", "Quit", G_CALLBACK(action_quit_cb)},
    {"Preset", NULL, "_Preset"},
    {"Store", NULL, "_Store Preset to Device", "<control>D", "Store Preset to Device", G_CALLBACK(action_store_cb)},
    {"Load", NULL, "_Load Preset from File", "<control>O", "Load Preset from File", G_CALLBACK(action_open_preset_cb)},
    {"Save", NULL, "_Save Preset to File", "<control>S", "Save Preset to File", G_CALLBACK(action_save_preset_cb)},
    {"Help", NULL, "_Help"},
    {"About", NULL, "_About", "<control>A", "About", G_CALLBACK(action_show_about_dialog_cb)},
};
static guint n_entries = G_N_ELEMENTS(entries);

static const gchar *menu_info =
"<ui>"
" <menubar name='MenuBar'>"
"  <menu action='File'>"
"   <separator/>"
"   <menuitem action='Quit'/>"
"  </menu>"
"  <menu action='Preset'>"
"   <menuitem action='Store'/>"
"   <separator/>"
"   <menuitem action='Load'/>"
"   <menuitem action='Save'/>"
"  </menu>"
"  <menu action='Help'>"
"   <menuitem action='About'/>"
"  </menu>"
" </menubar>"
"</ui>";

#endif /* DOXYGEN_SHOULD_SKIP_THIS */

/**
 *  \param ui GtkUIManager to lookup actions
 *  \param path path to action
 *  \param window toplevel window
 *
 *  Sets action object "window" data to toplevel window.
 **/
static void add_action_data(GtkUIManager *ui, const gchar *path, GtkWidget *window)
{
    GtkAction *action;

    G_GNUC_BEGIN_IGNORE_DEPRECATIONS
    action = gtk_ui_manager_get_action(ui, path);
    G_GNUC_END_IGNORE_DEPRECATIONS
    g_return_if_fail(action != NULL);

    g_object_set_data(G_OBJECT(action), "window", window);
}

/**
 *  \param window toplevel window
 *  \param vbox vbox to hold menubar
 *
 *  Creates menubar (adds accel group to toplevel window as well) and packs it into vbox.
 **/
static void add_menubar(GtkWidget *window, GtkWidget *vbox)
{
    GtkUIManager *ui;
    GtkActionGroup *actions;
    GError *error = NULL;

    /* TODO(deprecation): GtkUIManager/GtkActionGroup/GtkAction are
     * deprecated in GTK 3.10+. They still work in GTK3 and keep this code
     * simple, but should be migrated to GMenuModel/GAction/GtkBuilder or
     * GtkApplication menus before a GTK4 port. Warnings are intentionally
     * silenced here until that migration is planned. */
    G_GNUC_BEGIN_IGNORE_DEPRECATIONS
    actions = gtk_action_group_new("Actions");
    gtk_action_group_add_actions(actions, entries, n_entries, NULL);

    ui = gtk_ui_manager_new();
    gtk_ui_manager_insert_action_group(ui, actions, 0);
    g_object_unref(actions);
    gtk_window_add_accel_group(GTK_WINDOW(window), gtk_ui_manager_get_accel_group(ui));

    if (!gtk_ui_manager_add_ui_from_string(ui, menu_info, -1, &error)) {
        g_warning("building menus failed: %s", error->message);
        g_error_free(error);
        error = NULL;
    }
    gtk_box_pack_start(GTK_BOX(vbox),
                       gtk_ui_manager_get_widget(ui, "/MenuBar"),
                       FALSE, FALSE, 0);
    G_GNUC_END_IGNORE_DEPRECATIONS

    add_action_data(ui, "/MenuBar/File/Quit", window);
    add_action_data(ui, "/MenuBar/Preset/Store", window);
    add_action_data(ui, "/MenuBar/Preset/Save", window);
    add_action_data(ui, "/MenuBar/Preset/Load", window);
    add_action_data(ui, "/MenuBar/Help/About", window);

    g_object_unref(ui);
}

static gint widget_tree_key_compare_func(gconstpointer a, gconstpointer b, gpointer data)
{
    gint position_a = GPOINTER_TO_INT(a) & 0xFF0000;
    gint position_b = GPOINTER_TO_INT(b) & 0xFF0000;

    if (position_a > position_b) {
        return 1;
    } else if (position_a == position_b) {
        gint val_a = GPOINTER_TO_INT(a) & 0xFFFF;
        gint val_b = GPOINTER_TO_INT(b) & 0xFFFF;
        return val_a - val_b;
    } else
        return -1;
}

static void gui_rebuild_editor(void)
{
    int i, x, selected = effect_notebook ? gtk_notebook_get_current_page(GTK_NOTEBOOK(effect_notebook)) : 0;
    allow_send = FALSE;
    if (widget_tree) { g_tree_destroy(widget_tree); widget_tree = NULL; }
    if (effect_notebook) gtk_widget_destroy(effect_notebook);
    if (editor_data) g_ptr_array_free(editor_data, TRUE);
    editor_data = g_ptr_array_new_with_free_func(g_free);
    effect_notebook = gtk_notebook_new();
    gtk_box_pack_start(GTK_BOX(editor_parent), effect_notebook, TRUE, TRUE, 2);
    widget_tree = g_tree_new_full(widget_tree_key_compare_func, NULL, NULL, (GDestroyNotify)widget_tree_elem_free);
    view_device = gdigi_session_device(controller_session(app_controller));
    gtk_notebook_set_show_tabs(GTK_NOTEBOOK(effect_notebook), view_device->n_pages > 1);
    for (i = 0; i < view_device->n_pages; ++i) {
        const EffectPage *page = &view_device->pages[i];
        int rows = gui_page_rows(view_device, i);
        int columns = (page->n_effects + rows - 1) / rows;
        GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0), *row = NULL;
        gtk_notebook_append_page(GTK_NOTEBOOK(effect_notebook), vbox, gtk_label_new(page->name));
        for (x = 0; x < page->n_effects; ++x) {
            if (x % columns == 0) {
                row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
                gtk_box_pack_start(GTK_BOX(vbox), row, TRUE, TRUE, 2);
            }
            gtk_box_pack_start(GTK_BOX(row), create_vbox(page->effects[x].effect,
                page->effects[x].amt, page->effects[x].label), TRUE, TRUE, 2);
        }
    }
    gui_render_state();
    gtk_widget_show_all(effect_notebook);
    gtk_notebook_set_current_page(GTK_NOTEBOOK(effect_notebook), selected);
    allow_send = TRUE;
}
static void gui_view_event(GdigiController *controller, const GdigiEvent *event, void *data)
{
    const GdigiSession *session = controller_session(controller);
    (void)data;
    switch (event->type) {
    case GDIGI_EVENT_CONNECTED:
        if (event->status == GDIGI_UNSUPPORTED) {
            const Device *compatibility = NULL;
            if (!unsupported_device_dialog(&compatibility)) {
                controller_disconnect(controller, GDIGI_UNSUPPORTED);
                break;
            }
            controller_use_profile(controller, compatibility);
        }
        gui_rebuild_editor();
        gtk_window_set_title(GTK_WINDOW(main_window), gdigi_session_device(session)->name);
        g_object_set_data(G_OBJECT(preset_store), "device", (gpointer)gdigi_session_device(session));
        gtk_tree_store_clear(preset_store); fill_store(preset_store);
        break;
    case GDIGI_EVENT_DISCONNECTED:
        gtk_window_set_title(GTK_WINDOW(main_window), "gdigi (offline)");
        gui_rebuild_editor();
        gtk_tree_store_clear(preset_store); fill_store(preset_store);
        if (event->status != GDIGI_OK && event->status != GDIGI_UNSUPPORTED)
            show_error_message(main_window, gdigi_status_string(event->status));
        break;
    case GDIGI_EVENT_PARAMETER:
        if (event->origin == GDIGI_DEVICE) {
            const Preset *state = event->parameter.position == GLOBAL_POSITION ?
                gdigi_session_globals(session) : gdigi_session_current(session);
            const SettingParam *parameter = gdigi_preset_find(state, event->parameter.id, event->parameter.position);
            if (parameter) apply_setting_param_to_gui(parameter);
        }
        break;
    case GDIGI_EVENT_PRESET:
        if (view_device != gdigi_session_device(session)) {
            gui_rebuild_editor();
            g_object_set_data(G_OBJECT(preset_store), "device", (gpointer)gdigi_session_device(session));
            gtk_tree_store_clear(preset_store); fill_store(preset_store);
        } else gui_render_state();
        break;
    case GDIGI_EVENT_ASSIGNMENTS: gui_rebuild_editor(); break;
    case GDIGI_EVENT_PRESET_NAMES:
        gtk_tree_store_clear(preset_store); fill_store(preset_store);
        gtk_tree_view_expand_all(GTK_TREE_VIEW(preset_tree));
        break;
    case GDIGI_EVENT_ERROR: show_error_message(main_window, gdigi_status_string(event->status)); break;
    default: break;
    }
}
static gboolean window_delete(GtkWidget *widget, GdkEvent *event, gpointer data)
{
    (void)widget; (void)event; (void)data;
    gtk_main_quit();
    return TRUE;
}

/**
 *  Creates main window.
 **/
void gui_create(GdigiController *controller)
{
    GtkWidget *window;
    GtkWidget *vbox;
    GtkWidget *hbox;
    GtkWidget *widget;
    GtkWidget *sw;             /* scrolled window to carry preset treeview */
    GdkPixbuf *icon;

    const Device *device = gdigi_session_device(controller_session(controller));
    app_controller = controller;
    controller_set_view(controller, gui_view_event, NULL);
    window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    main_window = window;
    if (!gdigi_session_connected(controller_session(controller)))
        gtk_window_set_title(GTK_WINDOW(window), "gdigi (offline)");
    else if (device && device->name)
        gtk_window_set_title(GTK_WINDOW(window), device->name);
    else
        gtk_window_set_title(GTK_WINDOW(window), "gdigi");

    /* TODO(deprecation): gdk_pixbuf_new_from_inline is deprecated in
     * GdkPixbuf 2.32+. gdigi currently ships the icon as inline C data
     * (images/gdigi_icon.h). Replace with a runtime resource/load path
     * (gdk_pixbuf_new_from_resource or gdk_pixbuf_new_from_file from an
     * installed icon path) and drop the inline header when convenient. */
    G_GNUC_BEGIN_IGNORE_DEPRECATIONS
    icon = gdk_pixbuf_new_from_inline(-1, gdigi_icon, FALSE, NULL);
    G_GNUC_END_IGNORE_DEPRECATIONS
    gtk_window_set_icon(GTK_WINDOW(window), icon);
    gtk_window_set_default_icon(icon);

#ifdef __APPLE__
    if (icon != NULL) {
        gchar *buffer = NULL;
        gsize buffer_size = 0;
        GdkPixbuf *square = NULL;
        int iw = gdk_pixbuf_get_width(icon);
        int ih = gdk_pixbuf_get_height(icon);
        int side = MAX(iw, ih);
        square = gdk_pixbuf_new(GDK_COLORSPACE_RGB, TRUE, 8, side, side);
        if (square != NULL) {
            gdk_pixbuf_fill(square, 0x00000000);
            gdk_pixbuf_copy_area(icon, 0, 0, iw, ih, square,
                                 (side - iw) / 2, (side - ih) / 2);
        }
        if (gdk_pixbuf_save_to_buffer(square ? square : icon, &buffer, &buffer_size,
                                      "png", NULL, NULL)) {
            id nsData = ((id (*)(id, SEL, const void *, unsigned long))objc_msgSend)(
                (id)objc_getClass("NSData"), sel_registerName("dataWithBytes:length:"),
                buffer, (unsigned long)buffer_size);
            id nsImage = ((id (*)(id, SEL, id))objc_msgSend)(
                ((id (*)(id, SEL))objc_msgSend)((id)objc_getClass("NSImage"),
                                                sel_registerName("alloc")),
                sel_registerName("initWithData:"), nsData);
            id nsApp = ((id (*)(id, SEL))objc_msgSend)((id)objc_getClass("NSApplication"),
                                                       sel_registerName("sharedApplication"));
            ((void (*)(id, SEL, id))objc_msgSend)(nsApp,
                                                  sel_registerName("setApplicationIconImage:"),
                                                  nsImage);
            g_free(buffer);
        }
        if (square != NULL) {
            g_object_unref(square);
        }
    }
#endif

    vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_container_add(GTK_CONTAINER(window), vbox);

    add_menubar(window, vbox);

    hbox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_box_pack_start(GTK_BOX(vbox), hbox, TRUE, TRUE, 0);

    sw = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sw), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_box_pack_start(GTK_BOX(hbox), sw, FALSE, FALSE, 0);

    widget = create_preset_tree(device);
    gtk_container_add(GTK_CONTAINER(sw), widget);

    preset_tree = widget;
    editor_parent = hbox;
    knob_anim = gtk_knob_animation_new_from_inline();
    gui_rebuild_editor();
    gtk_widget_show_all(window);
    gtk_window_present(GTK_WINDOW(window));
    {
        GdkWindow *gdkwin = gtk_widget_get_window(window);
        if (gdkwin != NULL) {
            gdk_window_raise(gdkwin);
            gdk_window_focus(gdkwin, GDK_CURRENT_TIME);
        }
    }
#ifdef __APPLE__
    {
        id nsApp = ((id (*)(id, SEL))objc_msgSend)((id)objc_getClass("NSApplication"),
                                                   sel_registerName("sharedApplication"));
        ((void (*)(id, SEL, BOOL))objc_msgSend)(nsApp,
                                                sel_registerName("activateIgnoringOtherApps:"),
                                                YES);
    }
#endif

    g_signal_connect(G_OBJECT(window), "delete_event", G_CALLBACK(window_delete), NULL);
}

/**
 *  Frees memory allocated by gui_create which is not explicitly freed when main window is destroyed.
 **/
void gui_free(void)
{
    allow_send = FALSE;
    g_tree_destroy(widget_tree); widget_tree = NULL;
    gtk_widget_destroy(main_window); main_window = NULL;
    g_ptr_array_free(editor_data, TRUE); editor_data = NULL;
    gtk_knob_animation_free(knob_anim); knob_anim = NULL;
    app_controller = NULL;
}

/**
 *  \param device Variable to hold device information
 *
 *  Displays dialogbox stating that device is unsupported.
 *
 *  \return TRUE if user selects "compatibility mode", otherwise FALSE.
 **/
gboolean unsupported_device_dialog(const Device **device)
{
    int n_supported_devices = gdigi_n_supported_devices();

    GtkWidget *dialog;
    GtkWidget *label;
    GtkWidget *combo_box;
    GtkWidget *vbox;
    int x;

    dialog = gtk_dialog_new_with_buttons("Unsupported device",
                                         NULL, GTK_DIALOG_MODAL,
                                         "_Cancel", GTK_RESPONSE_CANCEL,
                                         "_OK", GTK_RESPONSE_ACCEPT,
                                         NULL);

    vbox = gtk_dialog_get_content_area(GTK_DIALOG(dialog));

    label = gtk_label_new("Your device appears to be unsupported by gdigi.\n"
                          "As some of the settings may be common between different devices,\n"
                          "you can now select compatibility mode with one of the supported devices.\n"
                          "Please take a look at gdigi's HACKING file.");
    gtk_container_add(GTK_CONTAINER(vbox), label);

    combo_box = gtk_combo_box_text_new();
    for (x=0; x<n_supported_devices; x++) {
        gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(combo_box),
                                  NULL, gdigi_supported_device(x)->name);
    }

    gtk_container_add(GTK_CONTAINER(vbox), combo_box);

    gtk_widget_show_all(vbox);
    if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT) {
        gint number = gtk_combo_box_get_active(GTK_COMBO_BOX(combo_box));
        if (number != -1 && number <n_supported_devices) {
            g_message("Starting %s compatibility mode",
                      gdigi_supported_device(number)->name);
            *device = gdigi_supported_device(number);
            gtk_widget_destroy(dialog);
            return TRUE;
        }
    }

    gtk_widget_destroy(dialog);
    return FALSE;
}

/**
 *  \param devices List containing the available Digitech devices.
 *
 *  Displays dialogbox for choosing a device.
 *
 *  \return Index of the selected device or -1 on failure.
 **/
gint select_device_dialog(const GdigiMidiDevices *devices)
{
    GtkWidget *dialog;
    GtkWidget *label;
    GtkWidget *combo_box;
    GtkWidget *vbox;
    size_t i;

    dialog = gtk_dialog_new_with_buttons("Select Digitech device",
                                         NULL, GTK_DIALOG_MODAL,
                                         "_Cancel", GTK_RESPONSE_CANCEL,
                                         "_OK", GTK_RESPONSE_ACCEPT,
                                         NULL);

    vbox = gtk_dialog_get_content_area(GTK_DIALOG(dialog));

    label = gtk_label_new("You have multiple Digitech devices, select one.\n");
    gtk_container_add(GTK_CONTAINER(vbox), label);

    combo_box = gtk_combo_box_text_new();
    for (i = 0; i < devices->count; ++i)
        gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(combo_box), NULL, devices->ports[i]);
    gtk_combo_box_set_active(GTK_COMBO_BOX(combo_box), 0);

    gtk_container_add(GTK_CONTAINER(vbox), combo_box);

    gtk_widget_show_all(vbox);
    if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT) {
        gint number = gtk_combo_box_get_active(GTK_COMBO_BOX(combo_box));
        if (number != -1) {
            gtk_widget_destroy(dialog);
            return (number);
        }
    }

    gtk_widget_destroy(dialog);
    return  -1;
}
