# Data Format

All data is little-endian and aligned to 4-byte boundaries. Byte `0x00` is used
as padding to preserve alignment.

## Scalar Type
A scalar is always stored as a word (4 bytes) or a double word (8 bytes).

## Object Type

```
|30bit|
xx...xx11 -> object
|  X words  |
```
An object that fits in its slot is embedded in full. Otherwise, the first
word of the slot holds an offset to the out-of-line object. The low two bits
are `11` and the upper 30 bits give the forward distance in 4-byte words
from the offset word to the first word of the object. An embedded object
never has `11` in the low two bits of its first word. This distinction
applies only to object slots. Scalar values can have any low bits.

### Object layout

Each object and all its descendants must occupy one contiguous range of
words in depth-first order. A container begins with its header, any sections
or index, and all its slots. Its out-of-line children must follow immediately
in slot order, skipping slots without offsets.

| Container | Slot order |
| --- | --- |
| Message | Increasing field number |
| General array | Increasing element index |
| Map | Stored pair order, key before value within each pair |

Each child's complete subtree must end where the next out-of-line child
begins. The last subtree ends at the end of the container. Each offset must
point to the start of its own child. Sharing a child between slots, leaving
gaps between subtrees, and referencing data in another subtree are invalid.

For example, if a message has out-of-line fields `child` and `description`
in that order, and `child` has an out-of-line field `note`, the layout is

```
[message header and slots] [child header and slots] [note] [description]
                           |<---- complete child range --->|
```

Copying `child` as a unit must include `note`, even if the copying program
does not recognize that field. Decoding and re-encoding with an older schema
may drop [unknown fields](schema.md#unknown-fields-and-schema-evolution).

## Array
```
|header|
xx...xyy element element element ... [object...]
```
The two lowest bits of an array header encode the element size in words; the
remaining bits encode the number of elements.

- A **byte array** header is stored as a varint and has element size 0.
- A **general array** header is stored as a word. Element size 3 denotes
  embedded objects occupying three words, so that representation is non-empty.

## Map
```
| header |
yyzzxx...x [index] key value key value key value ... [object...]
```
A map header is stored as a word. Bits 31–30 encode the key size in words,
bits 29–28 encode the value size in words, and bits 27–0 encode the number of
key-value pairs. Key and value sizes must be nonzero. A map with more than one
element stores an index before its key-value pairs.
```
seed bitmap [offset table]
```
The index is based on the [BDZ algorithm](https://cmph.sourceforge.net/bdz.html)
and consists of a 4-byte seed, an 8-byte-aligned bitmap, and an offset table.

## Message
```
|24bit||8bit| |14bit||50bit|
_______xx...x yy...yy_______ ... field field field ... [object...]
|   header  | |   section  |
```
Message fields are organized into sections. The first 12 fields form the
default section; each subsequent group of 25 fields forms an extended section.
The message header is one word whose lowest byte stores the number of extended
sections. Each extended section is a double word; its highest 14 bits record
the word offset of the section's first field. Every field uses 2 bits to encode
its size in words, with 0 meaning omitted. A message can contain at most 6387
fields.


## Schema Mapping
```
bool,enum,fixed32,int32,uint32,float -> word
fixed64,int64,uint64,double          -> double word
bytes,string,repeated bool           -> byte array
repeated T                           -> general array
map                                  -> map
message                              -> message
```
