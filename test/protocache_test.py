import gc
import math
import os
import subprocess
import sys
import textwrap
import unittest
import weakref
from collections import UserDict
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "python"))
sys.path.insert(0, str(Path(__file__).resolve().parent))

try:
    import protocache as pc
    import test_pc
except ImportError as exc:  # pragma: no cover - depends on local extension build
    raise unittest.SkipTest(
        "build the Python extension first: cd python && python3 setup.py build_ext --inplace"
    ) from exc


def _load_root():
    return test_pc.Main.Deserialize((Path(__file__).resolve().parent / "test.pc").read_bytes())


def _recursive_types(kind):
    if kind == "message":
        class Node(pc.Message):
            pass
        Node._schema = (("child", 0, False, pc.NONE, pc.MESSAGE, Node),)
        types = [Node]
    elif kind in ("array", "map"):
        base = pc.Array if kind == "array" else pc.Map
        class Node(base):
            pass
        Node.schema = (pc.NONE if kind == "array" else pc.STRING,
                       pc.ARRAY if kind == "array" else pc.MAP, Node)
        types = [Node]
    else:
        class Node(pc.Message):
            pass
        class Children(pc.Array):
            pass
        Node._schema = (("children", 0, False, pc.NONE, pc.ARRAY, Children),)
        Children.schema = (pc.NONE, pc.MESSAGE, Node)
        types = [Node, Children]
    for cls in types:
        cls._get_internal_schema()
    return [weakref.ref(cls) for cls in types]


class ProtoCachePythonTest(unittest.TestCase):
    def test_basic_scalars_and_nested_message(self):
        root = _load_root()

        self.assertEqual(root.i32, -999)
        self.assertEqual(root.u32, 1234)
        self.assertEqual(root.i64, -9876543210)
        self.assertEqual(root.u64, 98765432123456789)
        self.assertTrue(root.flag)
        self.assertEqual(root.mode, test_pc.Mode.MODE_C)
        self.assertEqual(root.str, "Hello World!")
        self.assertEqual(root.data, b"abc123!?$*&()'-=@~")
        self.assertTrue(math.isclose(root.f32, -2.1, rel_tol=0.0, abs_tol=1e-6))
        self.assertEqual(root.f64, 1.0)

        leaf = root.object
        self.assertEqual(leaf.i32, 88)
        self.assertFalse(leaf.flag)
        self.assertEqual(leaf.str, "tmp")

        self.assertTrue(root.HasField(test_pc.Main._field_objectv))
        self.assertFalse(root.HasField(test_pc.Main._field_t_i32))

    def test_repeated_fields(self):
        root = _load_root()

        self.assertIsInstance(root.i32v, list)
        self.assertEqual(list(root.i32v), [1, 2])
        self.assertEqual(list(root.u64v), [12345678987654321])
        self.assertEqual(
            list(root.strv),
            [
                "abc",
                "apple",
                "banana",
                "orange",
                "pear",
                "grape",
                "strawberry",
                "cherry",
                "mango",
                "watermelon",
            ],
        )
        self.assertEqual(len(root.datav), 0)
        self.assertTrue(math.isclose(root.f32v[0], 1.1, rel_tol=0.0, abs_tol=1e-6))
        self.assertTrue(math.isclose(root.f32v[1], 2.2, rel_tol=0.0, abs_tol=1e-6))
        self.assertEqual(list(root.f64v), [9.9, 8.8, 7.7, 6.6, 5.5])
        self.assertEqual(list(root.flags), [True, True, False, True, False, False, False])

        objects = root.objectv
        self.assertEqual(len(objects), 3)
        self.assertEqual(objects[0].i32, 1)
        self.assertTrue(objects[1].flag)
        self.assertEqual(objects[2].str, "good luck!")

    def test_maps_and_containers(self):
        root = _load_root()

        index = root.index
        self.assertIsInstance(index, pc.Map)
        self.assertIsInstance(index, dict)
        self.assertEqual(len(index), 6)
        self.assertEqual(index["abc-1"], 1)
        self.assertEqual(index["abc-2"], 2)
        self.assertIsNone(index.get("abc-3"))
        with self.assertRaises(KeyError):
            _ = index["abc-4"]

        objects = root.objects
        self.assertEqual(len(objects), 4)
        self.assertEqual(objects[1].i32, 1)
        self.assertIsNone(objects.get(5))
        for key, value in objects.items():
            self.assertNotEqual(key, 0)
            self.assertEqual(value.i32, key)

        self.assertEqual([list(row) for row in root.matrix], [[1.0, 2.0, 3.0],
                                                              [4.0, 5.0, 6.0],
                                                              [7.0, 8.0, 9.0]])
        self.assertEqual(root.matrix[2][2], 9.0)
        self.assertIsInstance(root.matrix, pc.Array)

        vector = root.vector
        self.assertIsInstance(vector, pc.Array)
        self.assertEqual(len(vector), 2)
        self.assertEqual(len(vector[0]), 2)
        self.assertEqual(list(vector[0]["lv2"]), [21.0, 22.0])

        arrays = root.arrays
        self.assertIsInstance(arrays, pc.Map)
        self.assertEqual(list(arrays["lv5"]), [51.0, 52.0])

    def test_full_serialize_round_trip(self):
        root = _load_root()
        data = root.Serialize()
        self.assertEqual(len(data), len((Path(__file__).resolve().parent / "test.pc").read_bytes()))
        mirror = test_pc.Main.Deserialize(data)

        self.assertEqual(mirror.i32, -999)
        self.assertEqual(mirror.str, "Hello World!")
        self.assertEqual(mirror.object.i32, 88)
        self.assertEqual(list(mirror.i32v), [1, 2])
        self.assertEqual(list(mirror.flags), [True, True, False, True, False, False, False])
        self.assertEqual(mirror.index["abc-2"], 2)
        self.assertEqual(list(mirror.arrays["lv5"]), [51.0, 52.0])

        built = test_pc.Main(
            i32=-1,
            str="x",
            object=test_pc.Small(i32=7),
            i32v=[3, 4],
            index={"a": 9},
            matrix=test_pc.Vec2D([test_pc.Vec2D_Vec1D([1.0])]),
        )
        self.assertIsInstance(built.i32v, list)
        self.assertIsInstance(built.index, dict)
        loaded = test_pc.Main.Deserialize(built.Serialize())
        self.assertEqual(loaded.i32, -1)
        self.assertEqual(loaded.str, "x")
        self.assertEqual(loaded.object.i32, 7)
        self.assertEqual(list(loaded.i32v), [3, 4])
        self.assertEqual(loaded.index, {"a": 9})
        self.assertEqual([list(row) for row in loaded.matrix], [[1.0]])

    def test_deserialize_accepts_memoryview_slice(self):
        data = test_pc.Main(i32=42, str="slice").Serialize()
        view = memoryview(b"x" + data)[1:]
        loaded = test_pc.Main.Deserialize(view)

        self.assertEqual(loaded.i32, 42)
        self.assertEqual(loaded.str, "slice")

    def test_view_indices_do_not_wrap(self):
        raw = test_pc.Main(i32=7, i32v=[8], strv=["abc"]).Serialize()
        view = pc._protocache.MessageView.from_bytes(raw)
        self.assertEqual(view.get(0, pc.I32), 7)
        for method, args in ((view.has_field, ()), (view.get, (pc.I32,)),
                             (view.get_array, ()), (view.get_map, ())):
            with self.assertRaises(OverflowError):
                method(1 << 32, *args)

        for field, kind, first in ((test_pc.Main._field_i32v, pc.I32, 8),
                                   (test_pc.Main._field_strv, pc.STRING, "abc")):
            array = view.get_array(field)
            self.assertEqual(array.get(0, kind), first)
            with self.assertRaises((IndexError, OverflowError)):
                array.get(1 << 32, kind)

    def test_deserialize_materializes_before_return(self):
        source = bytearray(test_pc.Main(i32=7, str="stable", data=b"payload").Serialize())
        loaded = test_pc.Main.Deserialize(memoryview(source))
        source[:] = b"\0" * len(source)

        self.assertEqual(loaded.i32, 7)
        self.assertEqual(loaded.str, "stable")
        self.assertEqual(loaded.data, b"payload")

    def test_compress_decompress(self):
        data = test_pc.Main(i32=7, str="zip", flags=[True, False, True]).Serialize()
        packed = pc.compress(memoryview(data))

        self.assertIsInstance(packed, bytes)
        self.assertEqual(pc.decompress(packed), data)
        self.assertEqual(pc.decompress(pc.compress(b"")), b"")

        with self.assertRaises(ValueError):
            pc.decompress(b"\xff")

    def test_schema_named_field(self):
        class Weird(pc.Message):
            _field_schema = 0

        Weird._schema = (("schema", Weird._field_schema, False, pc.NONE, pc.I32, None),)

        obj = Weird(schema=7)
        self.assertFalse(obj.HasField(Weird._field_schema))
        self.assertEqual(Weird.Deserialize(obj.Serialize()).schema, 7)

    def test_message_fields_named_self_and_present(self):
        class Record(pc.Message):
            _schema = (
                ("self", 0, False, pc.NONE, pc.I32, None),
                ("_present", 1, False, pc.NONE, pc.I32, None),
            )

        for value in (0, 12):
            obj = Record(self=7, _present=value)
            self.assertFalse(obj.HasField(0))
            loaded = Record.Deserialize(obj.Serialize())
            self.assertEqual(loaded.self, 7)
            self.assertEqual(loaded._present, value)
            self.assertTrue(loaded.HasField(0))
            self.assertEqual(loaded.HasField(1), value != 0)

    def test_constructed_message_is_sparse_until_deserialized(self):
        obj = test_pc.Main(i32=7)
        self.assertFalse(obj.HasField(test_pc.Main._field_i32))
        with self.assertRaises(AttributeError):
            _ = obj.str

        loaded = test_pc.Main.Deserialize(obj.Serialize())
        self.assertEqual(loaded.i32, 7)
        self.assertEqual(loaded.str, "")
        self.assertTrue(loaded.HasField(test_pc.Main._field_i32))
        self.assertFalse(loaded.HasField(test_pc.Main._field_str))

    def test_schema_contract(self):
        self.assertEqual(pc.NONE, 0)
        self.assertIsInstance(test_pc.Main._schema, tuple)

        schema = test_pc.Main._schema
        self.assertIsInstance(schema, tuple)
        self.assertTrue(all(len(field) == 6 for field in schema))

        fields = {field[0]: field for field in schema}
        self.assertEqual(fields["i32"], ("i32", test_pc.Main._field_i32, False, pc.NONE, pc.I32, None))
        self.assertEqual(fields["object"][2:], (False, pc.NONE, pc.MESSAGE, test_pc.Small))

        i32v = fields["i32v"]
        self.assertEqual(i32v[2:], (True, pc.NONE, pc.I32, None))

        matrix = fields["matrix"]
        self.assertEqual(matrix[2:], (False, pc.NONE, pc.ARRAY, test_pc.Vec2D))

        index = fields["index"]
        self.assertEqual(index[2:], (True, pc.STRING, pc.I32, None))

        arrays = fields["arrays"]
        self.assertEqual(arrays[2:], (False, pc.NONE, pc.MAP, test_pc.ArrMap))

    def test_schema_rejects_wrong_tuple_size(self):
        with self.assertRaises(ValueError):
            pc._protocache.compile_schema((("i32", test_pc.Main._field_i32, pc.I32),))

    def test_empty_schema_is_read_only(self):
        class Retired(pc.Message):
            _schema = ()

        raw = test_pc.Small(i32=42).Serialize()
        retired = Retired.Deserialize(raw)
        self.assertFalse(retired.HasField(0))
        with self.assertRaisesRegex(ValueError, "active fields"):
            retired.Serialize()
        self.assertEqual(test_pc.Deprecated().Serialize(), bytes(4))

    def test_schema_field_ids(self):
        def field(name, field_id):
            return (name, field_id, False, pc.NONE, pc.I32, None)

        class Last(pc.Message):
            _schema = (field("value", 6386),)

        self.assertEqual(Last.Deserialize(Last(value=7).Serialize()).value, 7)
        for field_id in (-1, 6387, 1 << 32, 1 << 80):
            with self.subTest(field_id=field_id), self.assertRaises((ValueError, OverflowError)):
                pc._protocache.compile_schema((field("value", field_id),))
        with self.assertRaisesRegex(ValueError, "duplicate"):
            pc._protocache.compile_schema((field("one", 0), field("two", 0)))

    def test_out_of_order_schema_writes_segments_by_field_id(self):
        class Reversed(pc.Message):
            _schema = (("data", 7, False, pc.NONE, pc.BYTES, None),
                       ("str", 6, False, pc.NONE, pc.STRING, None))

        values = dict(str="s" * 80, data=b"d" * 80)
        raw = Reversed(**values).Serialize()
        self.assertEqual(raw, test_pc.Main(**values).Serialize())
        loaded = Reversed.Deserialize(raw)
        self.assertEqual((loaded.data, loaded.str), (values["data"], values["str"]))
        self.assertTrue(loaded.HasField(7))

    def test_nested_message_uses_subclass_schema(self):
        class Child(test_pc.Small):
            _schema = (("value", 0, False, pc.NONE, pc.I32, None),)

        class Parent(pc.Message):
            _schema = (("child", 0, False, pc.NONE, pc.MESSAGE, Child),)

        test_pc.Small._get_internal_schema()
        raw = Parent(child=Child(value=7)).Serialize()
        self.assertEqual(Parent.Deserialize(raw).child.value, 7)
        Child._internal_schema = None
        self.assertEqual(Parent.Deserialize(raw).child.value, 7)

    def test_c_api_requires_compiled_schema(self):
        obj = test_pc.Main(i32=1)
        data = obj.Serialize()

        with self.assertRaises(TypeError):
            pc._protocache.serialize_model(obj, test_pc.Main._schema)

        with self.assertRaises(TypeError):
            pc._protocache.deserialize_model(test_pc.Main, data, test_pc.Main._schema)

    def test_container_type_contract(self):
        self.assertEqual(test_pc.Vec2D_Vec1D.schema, (pc.NONE, pc.F32, None))
        self.assertEqual(test_pc.Vec2D.schema, (pc.NONE, pc.ARRAY, test_pc.Vec2D_Vec1D))
        self.assertEqual(test_pc.ArrMap.schema, (pc.STRING, pc.ARRAY, test_pc.ArrMap_Array))

        class BrokenArray(pc.Array):
            schema = (pc.STRING, pc.I32, None)

        class BrokenMap(pc.Map):
            schema = (pc.NONE, pc.I32, None)

        class BrokenComplex(pc.Array):
            schema = (pc.NONE, pc.ARRAY, object())

        class RecursiveArray(pc.Array):
            pass
        RecursiveArray.schema = (pc.NONE, pc.ARRAY, RecursiveArray)

        with self.assertRaises(TypeError):
            BrokenArray([1]).Serialize()
        with self.assertRaises(TypeError):
            BrokenMap({"a": 1}).Serialize()
        with self.assertRaises(TypeError):
            BrokenComplex([]).Serialize()
        loaded_recursive = RecursiveArray.Deserialize(RecursiveArray([RecursiveArray()]).Serialize())
        self.assertEqual([list(item) for item in loaded_recursive], [[]])
        self.assertIsNotNone(RecursiveArray._internal_schema)

        obj = test_pc.Main(matrix=test_pc.Vec2D())
        with self.assertRaises(TypeError):
            pc._protocache.compile_schema(
                (("matrix", test_pc.Main._field_matrix, False, pc.NONE, pc.ARRAY, object()),)
            )

    def test_only_array_map_containers_serialize_standalone(self):
        row = test_pc.Vec2D_Vec1D([1.0, 2.0])
        self.assertEqual(list(test_pc.Vec2D_Vec1D.Deserialize(row.Serialize())), [1.0, 2.0])
        self.assertIsNotNone(test_pc.Vec2D_Vec1D._internal_schema)

        arrays = test_pc.ArrMap({"a": test_pc.ArrMap_Array([7.0])})
        loaded = test_pc.ArrMap.Deserialize(arrays.Serialize())
        self.assertEqual(list(loaded["a"]), [7.0])
        self.assertIsNotNone(test_pc.ArrMap._internal_schema)
        self.assertFalse(hasattr(pc._protocache, "Schema"))
        self.assertFalse(hasattr(pc._protocache, "Type"))
        self.assertFalse(hasattr(pc._protocache, "serialize_alias"))
        self.assertFalse(hasattr(pc._protocache, "deserialize_alias"))
        self.assertFalse(hasattr(pc._protocache, "serialize_alias_array"))
        self.assertFalse(hasattr(pc._protocache, "serialize_alias_map"))

        with self.assertRaises(TypeError):
            pc.Array([1]).Serialize()

        with self.assertRaises(TypeError):
            pc.Map({"a": 1}).Serialize()

    def test_map_key_serialization(self):
        for kind, keys in (
            (pc.STRING, ["", "a\0b", "中文" * 100]),
            (pc.I32, [-(1 << 31), 0, (1 << 31) - 1]),
            (pc.U32, [0, 1 << 31, (1 << 32) - 1]),
            (pc.I64, [-(1 << 63), 0, (1 << 63) - 1]),
            (pc.U64, [0, 1 << 63, (1 << 64) - 1]),
        ):
            with self.subTest(kind=kind):
                class Numbers(pc.Map):
                    schema = (kind, pc.I32, None)

                source = Numbers({key: i for i, key in enumerate(keys)})
                self.assertEqual(Numbers.Deserialize(source.Serialize()), source)

    def test_serialize_type_conversion_boundaries(self):
        loaded = test_pc.Main.Deserialize(test_pc.Main(f32=1, f64=2).Serialize())
        self.assertEqual(loaded.f32, 1.0)
        self.assertEqual(loaded.f64, 2.0)

        class Number:
            def __float__(self):
                return 2.5

        class IntWithFloat(int):
            def __float__(self):
                return 3.5

        class Index:
            def __index__(self):
                return 4

        values = [1, Number(), IntWithFloat(7), Index(), -0.0]
        loaded = test_pc.Main.Deserialize(test_pc.Main(f32v=values, f64v=values).Serialize())
        for decoded in (loaded.f32v, loaded.f64v):
            self.assertEqual(decoded, [1.0, 2.5, 3.5, 4.0, -0.0])
            self.assertEqual(math.copysign(1, decoded[-1]), -1)
        with self.assertRaises(OverflowError):
            test_pc.Main(f64v=[1 << 1100]).Serialize()
        with self.assertRaises(TypeError):
            test_pc.Main(f32v=[1.0, object()]).Serialize()

        for value in (0, 1 << 63, (1 << 64) - 1):
            loaded = test_pc.Main.Deserialize(test_pc.Main(u64=value).Serialize())
            self.assertEqual(loaded.u64, value)
            self.assertEqual(loaded.HasField(test_pc.Main._field_u64), value != 0)
        with self.assertRaises(OverflowError):
            test_pc.Main(u64=1 << 64).Serialize()

        with self.assertRaises(TypeError):
            test_pc.Main(flag="yes").Serialize()

    def test_serialize_rejects_wide_python_compatibility(self):
        class SmallChild(test_pc.Small):
            pass

        with self.assertRaises(TypeError):
            test_pc.Main(i32=True).Serialize()

        with self.assertRaises(TypeError):
            test_pc.Main(i32v=[1, True]).Serialize()

        with self.assertRaises(TypeError):
            test_pc.Main(i32v=range(2)).Serialize()

        with self.assertRaises(TypeError):
            test_pc.Main(i32v=(1, 2)).Serialize()

        with self.assertRaises(TypeError):
            test_pc.Main(index=UserDict({"a": 1})).Serialize()

        with self.assertRaises(TypeError):
            test_pc.Main(object=SmallChild(i32=1)).Serialize()

        with self.assertRaises(TypeError):
            test_pc.Main(objectv=[SmallChild(i32=1)]).Serialize()


    def _run_isolated(self, source):
        # Keep a regression that crashes native code from taking down the suite.
        prefix = """
            import os
            if os.name == 'posix':
                import resource
                resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
        """
        result = subprocess.run(
            [sys.executable, "-c", textwrap.dedent(prefix) + textwrap.dedent(source)],
            env={**os.environ, "PYTHONPATH": str(ROOT / "python")},
            capture_output=True, text=True, timeout=30,
        )
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_recursive_compiled_schemas_are_collected(self):
        for kind in ("message", "array", "map", "mixed"):
            with self.subTest(kind=kind):
                refs = [ref for _ in range(30) for ref in _recursive_types(kind)]
                gc.collect()
                self.assertTrue(all(ref() is None for ref in refs))

    def test_recursion_errors_and_recovery(self):
        self._run_isolated("""
            import protocache as pc

            def expect_recursion(operation):
                try:
                    operation()
                except RecursionError:
                    return
                raise AssertionError('expected RecursionError')

            class Node(pc.Message): pass
            Node._schema = (("value", 0, False, pc.NONE, pc.I32, None),
                            ("child", 1, False, pc.NONE, pc.MESSAGE, Node))
            node = Node()
            node.child = node
            expect_recursion(node.Serialize)
            node.child = None
            assert Node.Deserialize(node.Serialize()).child is None

            class Rows(pc.Array): pass
            Rows.schema = (pc.NONE, pc.ARRAY, Rows)
            rows = Rows()
            rows.append(rows)
            expect_recursion(rows.Serialize)
            rows.clear()
            assert Rows.Deserialize(rows.Serialize()) == []

            class Maps(pc.Map): pass
            Maps.schema = (pc.STRING, pc.MAP, Maps)
            maps = Maps()
            maps['self'] = maps
            expect_recursion(maps.Serialize)
            maps.clear()
            assert Maps.Deserialize(maps.Serialize()) == {}

            # Shared children in separate branches are valid, even after errors.
            class Pair(pc.Message): pass
            Pair._schema = (("left", 0, False, pc.NONE, pc.MESSAGE, Node),
                            ("right", 1, False, pc.NONE, pc.MESSAGE, Node))
            leaf = Node(child=Node(value=7))
            out = Pair.Deserialize(Pair(left=leaf, right=leaf).Serialize())
            assert isinstance(out.left.child, Node)
            assert isinstance(out.right.child, Node)
        """)

    @unittest.skipUnless(sys.platform == "linux", "requires Linux address-space limits")
    def test_allocation_failure_raises_memory_error_and_recovers(self):
        self._run_isolated("""
            import os
            import resource
            import protocache as pc

            class Numbers(pc.Array): schema = (pc.NONE, pc.I32, None)
            numbers = Numbers([1] * 1000000)
            with open('/proc/self/statm') as statm:
                vm = int(statm.read().split()[0]) * os.sysconf('SC_PAGE_SIZE')
            old_limit = resource.getrlimit(resource.RLIMIT_AS)
            resource.setrlimit(resource.RLIMIT_AS, (vm + 2 * 1024 * 1024, old_limit[1]))
            try:
                try:
                    numbers.Serialize()
                except MemoryError:
                    pass
                else:
                    raise AssertionError('expected MemoryError')
            finally:
                resource.setrlimit(resource.RLIMIT_AS, old_limit)
            assert Numbers.Deserialize(Numbers([1, 2, 3]).Serialize()) == [1, 2, 3]
        """)

if __name__ == "__main__":
    unittest.main()
