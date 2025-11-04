# GStreamer Caps/Structure String Syntax

## Overview

This grammar defines the canonical representation of media type capabilities and properties in GStreamer.

Original document can be found [here](https://gitlab.freedesktop.org/gstreamer/gstreamer/-/blob/7f3702b5a563a61d925d6193349bc7f65aeeda59/subprojects/gstreamer/docs/random/caps_grammar)

## Goals
- UTF-8 clean
- Simple string representation for most use cases
- Forward-parsed grammar
- Robust string escaping

## Grammar Specification

### CAPS
```
CAPS = STRUCTURE [ ';' STRUCTURE ]* [';']
```

### STRUCTURE
```
STRUCTURE = STRUCTURE_NAME [ ',' FIELD ]*
```

### STRUCTURE_NAME
```
STRUCTURE_NAME = STRING
```

### FIELD
```
FIELD = FIELD_NAME '=' TYPED_VALUE
```

### FIELD_NAME
```
FIELD_NAME = SIMPLE_STRING
```

### TYPED_VALUE
```
TYPED_VALUE = SIMPLE_VALUE
            | LIST
            | SET
            | ARRAY
            | RANGE
            | TYPE_CAST
```

### SIMPLE_VALUE
```
SIMPLE_VALUE = AUTO_VALUE

AUTO_VALUE = [-+]?[0-9][0-9]*
           | [-+]?[0-9][0-9]*[.][0-9]*[eE][-+][0-9]*
           | STRING
```

### LIST
```
LIST = '{' TYPED_VALUE [ ',' TYPED_VALUE ]* '}'
```
- Mixed types allowed
- Unordered
- No type constraints
- Not a fixed type

### SET
```
SET = '(/set)' '{' TYPED_VALUE [ ',' TYPED_VALUE ]* '}'
    | '(' TYPE '/set)' '{' TYPE TYPED_VALUE [ ',' TYPE TYPED_VALUE ]* '}'
```
- Can be untyped or typed
- Unordered
- Fixed type if all inner elements are fixed

### ARRAY
```
ARRAY = '<' TYPE TYPED_VALUE [ ',' TYPE TYPED_VALUE ]* '>'
```
- Fixed type if all inner elements are fixed
- Ordered

### RANGE
```
RANGE = '[' TYPED_VALUE ',' TYPED_VALUE ']'
```
- Represents inclusive range
- Only support integer

### TYPE_CAST
```
TYPE_CAST = '(' TYPE ')' VALUE
          | '(' DEFAULT_TYPE ')'[LIST | ARRAY | RANGE]
          | '(' DEFAULT_TYPE /set')'[SET]
```

### VALUE
```
VALUE = STRING
```

### STRING
```
STRING = ["][^"]["]
       | ['][^'][']
       | SIMPLE_STRING
```

### SIMPLE_STRING
```
SIMPLE_STRING = [A-Za-z0-9_+-:./]+
```

### TYPE
```
TYPE = "int" | "i"
      | "float" | "f"
      | "double" | "d"
      | "fourcc" | "4"
      | "boolean" | "bool" | "b"
      | GTYPE
```

## Canonical Examples

```
# Basic structures
"audio/raw"
"audio/raw", rate=(int)44100
"audio/raw", rate=(int)44100, signed=(boolean)true

# Lists
"l-structure", l-field={ (int)1, (float)2.1 }
"l-structure", l-field=(int){ 1, 2 }

# Sets
"s-structure", s-field=(/set){ (int)1, (float)2.1 }
"s-structure", s-field=(int/set){ 1, 2, 4 }

# Arrays
"a-structure", a-field=< (int)1, (float)2.1>
"a-structure", a-field=(float)< 1.0, 2.1>

# Ranges
"r-structure", r-field=[1, 5]

# Complex example
"c-structure",
    l-field=(int){ 1, 2 },
    s-field=(int/set){ 1, 2, 4 },
    a-field=(float)< 1.0, 2.1>,
    r-field=[1, 5],
    inner-struc=(structure)[sub-struct, ss-field=1]


