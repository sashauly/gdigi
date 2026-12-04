/*
 *  Copyright (c) 2009 Tomasz Moń <desowin@gmail.com>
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

#ifndef GDIGI_EFFECTS_H
#define GDIGI_EFFECTS_H

#include "gdigi_ids.h"
#include "gdigi_types.h"

typedef enum {
  VALUE_TYPE_PLAIN  = 0,      /**< value displayed directly */
  VALUE_TYPE_SUFFIX = 1 << 0, /**< use suffix for displaying */
  VALUE_TYPE_OFFSET = 1 << 1, /**< use value offset */
  VALUE_TYPE_STEP   = 1 << 2, /**< use value step different than 1 */
  VALUE_TYPE_LABEL  = 1 << 3, /**< use value labels (overrides any other option) */
  VALUE_TYPE_EXTRA  = 1 << 4, /**< use extra values */
  VALUE_TYPE_DECIMAL= 1 << 5, /**< display decimal places */
  VALUE_TYPE_POSID  = 1 << 6, /**< Packed Position/ID: (pos << 16) | id */
  VALUE_TYPE_NONE   = 1 << 7, /**< no value displayed */
} ValueType;

typedef struct _EffectValues {
    double min;    /**< Minumum value */
    double max;    /**< Maximum value */
    int type;      /**< value type bitmask (ValueType) */

    const char *const *labels;   /**< value labels */
    int offset;    /**< value offset */
    double step;   /**< value step */
    const char *suffix;  /**< value suffix */

    const struct _EffectValues *extra;
                    /**< additional value range,
                         use it when there're different range types */
    int decimal;   /**< amount of decimal places to display */
} EffectValues;

typedef struct {
    const char *label;         /**< Parameter name */
    unsigned int id;             /**< ID (to set parameter) */
    unsigned int position;       /**< position */
    const EffectValues *values; /**< valid parameter values */
} EffectSettings;

typedef struct {
    unsigned int type;                /**< value (type) */
    const char *label;              /**< Effect name */
    const EffectSettings *settings;  /**< possible parameters */
    int settings_amt;         /**< possible parameters length */
} EffectGroup;

typedef struct {
    const char *label;       /**< Group label */
    unsigned int id;           /**< ID to set effect on/off, or if it isn't on/off group then -1 */
    unsigned int type;         /**< ID to set effect type */
    unsigned int position;     /**< position */
    const EffectGroup *group; /**< possible effect types */
    int group_amt;     /**< possible effect types length */
} Effect;

typedef struct {
    const char *label;   /**< base effect name */
    const Effect *effect; /**< list of supported effects */
    int amt;       /**< list of supported effects length */
} EffectList;

typedef struct {
    const char *name;
    const EffectList *effects;
    int n_effects;
} EffectPage;

typedef struct {
    const char *name;
    PresetBank bank;
} Banks;

enum product_id {
   RP150    = 1,
   RP250    = 2,
   GNX4     = 3,
   GNX3000  = 4,
   RP500    = 5,
   RP1000   = 6,
   RP155    = 7,
   RP255    = 8,
   RP355    = 9,
};

typedef struct {
    const char *name;
    unsigned char family_id;
    unsigned char product_id;
    const EffectPage *pages;
    int n_pages;
    const Banks *banks;
    int n_banks;
} Device;

const char *get_position(unsigned int position);
const char *gdigi_modifier_label(unsigned int id, unsigned int position,
                                const EffectValues **values);
void get_values_info(const EffectValues *values, double *min, double *max, int *custom);
const Device *gdigi_find_device(unsigned char family_id, unsigned char product_id);
size_t gdigi_n_supported_devices(void);
const Device *gdigi_supported_device(size_t index);

#endif
