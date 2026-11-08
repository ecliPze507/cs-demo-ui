package main

// A copy of a demo that CS2 can play, for demos that crash it (docs/validation.md, finding 57). Some recordings,
// FACEIT's among them, add an entry to the instancebaseline string table in their first packet and so carry the table
// in their first full packet too. CS2 skips back through that packet a few seconds after it loads a demo, and that
// skip ends the demo and crashes the game, with or without the plugin. Without the table in the full packet the demo
// loads, but a seek back into its first minute crashes CS2: it starts again from the string tables saved after the
// sign-on, which lack the entry. The copy moves the full packet's table into those saved tables. Every other byte
// stays as it was, but for the header's two offsets to the end of the file, which move with the two messages' sizes.

import (
	"bufio"
	"bytes"
	"encoding/binary"
	"errors"
	"fmt"
	"io"
	"os"

	"github.com/golang/snappy"
	"google.golang.org/protobuf/encoding/protowire"
)

const (
	demoStamp          = "PBDEMS2\x00"
	demoHeaderSize     = 16 // the stamp, then two int32 file offsets: the file info and the spawn groups at the end
	demStringTables    = 6  // EDemoCommands: the string tables saved after the sign-on
	demFullPacket      = 13
	demIsCompressed    = 64 // a flag on the command: the body is Snappy-compressed
	repairedTable      = "instancebaseline"
	repairSearchLimit  = 64 << 20 // the first full packet comes within the first megabyte
	repairMaxBodyBytes = 64 << 20
)

// errNoRepair: the demo plays as it is, or isn't one this repair knows.
var errNoRepair = errors.New("the demo needs no repair")

// A demo message: where it is in the file, its command and tick, and its body, decompressed.
type demoMessage struct {
	start, end    int64
	command, tick uint64
	body          []byte
}

// repairDemo writes the copy to outPath (through outPath.partial), or returns errNoRepair and writes nothing.
func repairDemo(demoPath, outPath string) error {
	in, err := os.Open(demoPath)
	if err != nil {
		return err
	}
	defer in.Close()
	reader := bufio.NewReaderSize(in, 1<<20)

	header := make([]byte, demoHeaderSize)
	if _, err := io.ReadFull(reader, header); err != nil {
		return fmt.Errorf("reading the header: %w", err)
	}
	if string(header[:8]) != demoStamp {
		return errNoRepair
	}
	info, err := in.Stat()
	if err != nil {
		return err
	}
	var signOn *demoMessage
	offset := int64(demoHeaderSize)
	for {
		start := offset
		command, n1, err := readVarint(reader)
		if err != nil {
			return errNoRepair
		}
		tick, n2, err := readVarint(reader)
		if err != nil {
			return errNoRepair
		}
		size, n3, err := readVarint(reader)
		if err != nil || size > repairMaxBodyBytes {
			return errNoRepair
		}
		offset += int64(n1+n2+n3) + int64(size)
		kind := command &^ demIsCompressed
		if kind != demFullPacket && (kind != demStringTables || signOn != nil) {
			if offset > repairSearchLimit {
				return errNoRepair
			}
			if _, err := reader.Discard(int(size)); err != nil {
				return errNoRepair
			}
			continue
		}
		body := make([]byte, size)
		if _, err := io.ReadFull(reader, body); err != nil {
			return errNoRepair
		}
		if command&demIsCompressed != 0 {
			if body, err = snappy.Decode(nil, body); err != nil {
				return fmt.Errorf("the message at %d: %w", start, err)
			}
		}
		message := &demoMessage{start: start, end: offset, command: command, tick: tick, body: body}
		if kind == demStringTables {
			signOn = message
			continue
		}
		return writePlayableCopy(in, info.Size(), outPath, header, signOn, message)
	}
}

// writePlayableCopy moves the first full packet's table into the saved string tables, when both have it and the full
// packet's has an entry the saved one lacks. A change to an entry's data alone doesn't crash CS2 (AK_spread_test).
func writePlayableCopy(in io.ReaderAt, size int64, outPath string, header []byte, signOn, full *demoMessage) error {
	fullPacket, table, err := takeFullPacketTable(full.body, repairedTable)
	if err != nil {
		return fmt.Errorf("the first full packet: %w", err)
	}
	if table == nil || signOn == nil {
		return errNoRepair
	}
	saved := map[string]bool{}
	for _, key := range tableKeys(findTable(signOn.body, repairedTable)) {
		saved[key] = true
	}
	added := false
	for _, key := range tableKeys(table) {
		added = added || !saved[key]
	}
	if !added {
		return errNoRepair
	}
	tables, replaced, err := replaceTable(signOn.body, table)
	if err != nil {
		return fmt.Errorf("the saved string tables: %w", err)
	}
	if !replaced {
		return errNoRepair
	}
	signOnMessage := encodeMessage(signOn.command, signOn.tick, tables)
	fullMessage := encodeMessage(full.command, full.tick, fullPacket)
	delta := int64(len(signOnMessage)) - (signOn.end - signOn.start) + int64(len(fullMessage)) - (full.end - full.start)
	moveEndOffsets(header, full.start, delta)
	return writeRepaired(outPath,
		bytes.NewReader(header),
		io.NewSectionReader(in, demoHeaderSize, signOn.start-demoHeaderSize),
		bytes.NewReader(signOnMessage),
		io.NewSectionReader(in, signOn.end, full.start-signOn.end),
		bytes.NewReader(fullMessage),
		io.NewSectionReader(in, full.end, size-full.end))
}

func encodeMessage(command, tick uint64, body []byte) []byte {
	if command&demIsCompressed != 0 {
		body = snappy.Encode(nil, body)
	}
	message := protowire.AppendVarint(nil, command)
	message = protowire.AppendVarint(message, tick)
	message = protowire.AppendVarint(message, uint64(len(body)))
	return append(message, body...)
}

func readVarint(r io.ByteReader) (value uint64, n int, err error) {
	for shift := uint(0); shift < 64; shift += 7 {
		b, err := r.ReadByte()
		if err != nil {
			return 0, n, err
		}
		n++
		value |= uint64(b&0x7F) << shift
		if b&0x80 == 0 {
			return value, n, nil
		}
	}
	return 0, n, errors.New("varint too long")
}

// takeFullPacketTable copies a CDemoFullPacket without the string table named name (CDemoStringTables.tables, field
// 1 of field 1), and returns that table (nil when there is none). Every other field is copied as it is.
func takeFullPacketTable(fullPacket []byte, name string) (out, table []byte, err error) {
	err = eachField(fullPacket, func(number protowire.Number, kind protowire.Type, field, value []byte) error {
		if number != 1 || kind != protowire.BytesType {
			out = append(out, field...)
			return nil
		}
		var tables []byte
		err := eachField(value, func(n protowire.Number, k protowire.Type, f, v []byte) error {
			if n == 1 && k == protowire.BytesType && table == nil && tableName(v) == name {
				table = v
				return nil
			}
			tables = append(tables, f...)
			return nil
		})
		if err != nil {
			return err
		}
		out = protowire.AppendTag(out, number, protowire.BytesType)
		out = protowire.AppendBytes(out, tables)
		return nil
	})
	return out, table, err
}

// replaceTable copies a CDemoStringTables with its table of table's name replaced by table.
func replaceTable(stringTables, table []byte) (out []byte, replaced bool, err error) {
	name := tableName(table)
	err = eachField(stringTables, func(number protowire.Number, kind protowire.Type, field, value []byte) error {
		if number == 1 && kind == protowire.BytesType && !replaced && tableName(value) == name {
			replaced = true
			out = protowire.AppendTag(out, number, protowire.BytesType)
			out = protowire.AppendBytes(out, table)
			return nil
		}
		out = append(out, field...)
		return nil
	})
	return out, replaced, err
}

// findTable is a CDemoStringTables' table of that name, or nil.
func findTable(stringTables []byte, name string) (table []byte) {
	eachField(stringTables, func(n protowire.Number, k protowire.Type, f, v []byte) error {
		if n == 1 && k == protowire.BytesType && table == nil && tableName(v) == name {
			table = v
		}
		return nil
	})
	return table
}

// tableKeys are a CDemoStringTables.table_t's entry keys (items, field 2; each item's str, field 1).
func tableKeys(table []byte) (keys []string) {
	eachField(table, func(n protowire.Number, k protowire.Type, f, item []byte) error {
		if n == 2 && k == protowire.BytesType {
			key := ""
			eachField(item, func(n2 protowire.Number, k2 protowire.Type, f2, v2 []byte) error {
				if n2 == 1 && k2 == protowire.BytesType {
					key = string(v2)
				}
				return nil
			})
			keys = append(keys, key)
		}
		return nil
	})
	return keys
}

// tableName is a CDemoStringTables.table_t's table_name (field 1), or "".
func tableName(table []byte) string {
	name := ""
	eachField(table, func(n protowire.Number, k protowire.Type, f, v []byte) error {
		if n == 1 && k == protowire.BytesType {
			name = string(v)
		}
		return nil
	})
	return name
}

// eachField calls fn with each field of a protobuf message: its number and wire type, the whole field as it is
// encoded, and for a length-delimited field its contents.
func eachField(b []byte, fn func(number protowire.Number, kind protowire.Type, field, value []byte) error) error {
	for len(b) > 0 {
		number, kind, tagLength := protowire.ConsumeTag(b)
		if tagLength < 0 {
			return protowire.ParseError(tagLength)
		}
		valueLength := protowire.ConsumeFieldValue(number, kind, b[tagLength:])
		if valueLength < 0 {
			return protowire.ParseError(valueLength)
		}
		field := b[:tagLength+valueLength]
		var value []byte
		if kind == protowire.BytesType {
			value, _ = protowire.ConsumeBytes(b[tagLength:])
		}
		if err := fn(number, kind, field, value); err != nil {
			return err
		}
		b = b[tagLength+valueLength:]
	}
	return nil
}

// moveEndOffsets moves the header's offsets that point past the message at start (the file info and spawn groups at
// the end of the file) by delta. Others, such as 0 in a demo cut short, stay.
func moveEndOffsets(header []byte, start, delta int64) {
	for _, at := range []int{8, 12} {
		value := int64(int32(binary.LittleEndian.Uint32(header[at:])))
		if value > start {
			binary.LittleEndian.PutUint32(header[at:], uint32(int32(value+delta)))
		}
	}
}

// writeRepaired writes the parts one after the other to outPath, through outPath.partial.
func writeRepaired(outPath string, parts ...io.Reader) error {
	partial := outPath + ".partial"
	out, err := os.Create(partial)
	if err != nil {
		return err
	}
	writer := bufio.NewWriterSize(out, 1<<20)
	if _, err = io.Copy(writer, io.MultiReader(parts...)); err == nil {
		err = writer.Flush()
	}
	if closeErr := out.Close(); err == nil {
		err = closeErr
	}
	if err == nil {
		err = os.Rename(partial, outPath)
	}
	if err != nil {
		os.Remove(partial)
	}
	return err
}
