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

#ifndef GDIGI_XML_H
#define GDIGI_XML_H


#include "effects.h"
typedef struct {
    unsigned int   type;
    const char *label;
} XmlLabel;

typedef struct {
    unsigned int           id;
    unsigned int           position;
    const char *label;
    const EffectValues *values;
    const XmlLabel *xml_labels;        /* 'type' id's have a label group. */
    unsigned int           xml_labels_amt;
} XmlSettings;

const XmlSettings *get_xml_settings(unsigned int id, unsigned int position);
bool value_is_extra(const EffectValues *values, int value);
const char *map_xml_value(const XmlSettings *xml, const EffectValues *values, int value);

#endif
