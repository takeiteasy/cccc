/*! @file
 * @brief Type, enum, member and global introspection.
 *
 * Part of cccc/reflection.h, which includes every part.
 */

#pragma once

#ifdef __CCCC__
#pragma cccc comptime
#endif

#include "handles.h"
#include "ast.h"

#ifdef __cplusplus
extern "C" {
#endif

// Type Lookup and Introspection
/*! @brief Look up a type by tag or typedef name.
 * @param name A name, or "struct X"/"union X"/"enum X" for a tag of that kind.
 * @return The matching Type*, or NULL if not found.
 * @details Convenience wrapper: FindType(name).
 */
Type *__builtin_ast_find_type(const char *name);

/*! @brief Check whether a type is currently in scope by name.
 * @param name The type name to look up.
 * @return True if the name resolves to a type, false otherwise.
 * @details Convenience wrapper: TypeExists(name).
 */
bool __builtin_ast_type_exists(const char *name);

/*! @brief Look up a type by name, resolving standard base-type spellings.
 * @param name The type name to look up. Any standard base-type spelling is
 *             accepted regardless of word order: "int", "unsigned char",
 *             "long long", "signed int", "long double _Complex", "bool", ...
 *             Otherwise the name is resolved as a typedef or tag; a "struct",
 *             "union" or "enum" prefix selects a tag of that kind.
 * @return The matching Type*.
 * @details An unresolved name is a hard comptime error, since the result
 *          normally flows straight into MakeArray()/MakeConst()/GlobalVar().
 *          Use FindType(name) or TypeExists(name) to probe for an optional
 *          type without erroring. Convenience wrapper: GetType(name).
 */
Type *__builtin_ast_get_type(const char *name);

/*! @brief Return the TypeKind tag of a type.
 * @param ty The type to inspect.
 * @return The type kind (TK_INT, TK_STRUCT, TK_PTR, ...).
 * @details Convenience wrapper: TypeKind(ty).
 */
TypeKind __builtin_ast_type_kind(Type *ty);

/*! @brief Return sizeof(ty) in bytes.
 * @param ty The type to inspect.
 * @return The size in bytes.
 * @details Convenience wrapper: TypeSize(ty).
 */
int __builtin_ast_type_size(Type *ty);

/*! @brief Return _Alignof(ty) in bytes.
 * @param ty The type to inspect.
 * @return The alignment in bytes.
 * @details Convenience wrapper: TypeAlign(ty).
 */
int __builtin_ast_type_align(Type *ty);

/*! @brief Test whether an integer type is unsigned.
 * @param ty The type to inspect.
 * @return True for unsigned integer types, false otherwise.
 * @details Convenience wrapper: TypeIsUnsigned(ty).
 */
bool __builtin_ast_type_is_unsigned(Type *ty);

/*! @brief Test whether a type is const-qualified.
 * @param ty The type to inspect.
 * @return True if ty has a const qualifier, false otherwise.
 * @details Convenience wrapper: TypeIsConst(ty).
 */
bool __builtin_ast_type_is_const(Type *ty);
/*! @brief Whether a type is volatile-qualified.
 * @param ty Type, or NULL. */
bool __builtin_ast_type_is_volatile(Type *ty);
/*! @brief Whether a type is _Atomic.
 * @param ty Type, or NULL. */
bool __builtin_ast_type_is_atomic(Type *ty);
/*! @brief Whether a type is a vector, whose kind is TK_ARRAY.
 * @param ty Type, or NULL. */
bool __builtin_ast_type_is_vector(Type *ty);
/*! @brief The width of an integer type: N for `_BitInt(N)`, otherwise its size
 * in bits. 0 for other types.
 * @param ty Type, or NULL. */
int __builtin_ast_type_bit_width(Type *ty);
/*! @brief The type without const, volatile, restrict or _Atomic.
 * @param ty Type, or NULL. */
Type *__builtin_ast_type_unqualified(Type *ty);
bool __builtin_ast_type_same(Type *a, Type *b);

/*! @brief Return the element type of a pointer or array.
 * @param ty The pointer/array type to inspect.
 * @return The base Type*, or NULL if ty is not a pointer or array.
 * @details Convenience wrapper: TypeBase(ty).
 */
Type *__builtin_ast_type_base(Type *ty);

/*! @brief Return the fixed length of an array type.
 * @param ty The array type to inspect.
 * @return The element count for TY_ARRAY types, -1 otherwise.
 * @details Convenience wrapper: TypeArrayLen(ty).
 */
int __builtin_ast_type_array_len(Type *ty);

/*! @brief Return the length of a variable-length array type.
 * @param ty The array type to inspect.
 * @return The length expression, or NULL for any other type and for `[*]`. In
 *         a function body it reads the value the declaration ran with; on a
 *         prototype's parameter type it names parameters (NodeParamIndex).
 * @details Convenience wrapper: TypeVlaLen(ty).
 */
Node *__builtin_ast_type_vla_len(Type *ty);

/*! @brief Return the return type of a function or block type.
 * @param ty The function or block type to inspect.
 * @return The return Type*, or NULL for any other type.
 * @details Convenience wrapper: TypeReturnType(ty).
 */
Type *__builtin_ast_type_return_type(Type *ty);

/*! @brief Return the number of declared parameters of a function or block type.
 * @param ty The function or block type to inspect.
 * @return The parameter count for a function or block type, -1 otherwise.
 * @details Convenience wrapper: TypeParamCount(ty).
 */
int __builtin_ast_type_param_count(Type *ty);

/*! @brief Return the type of the parameter at the given index.
 * @param ty The function or block type to inspect.
 * @param index Zero-based parameter index.
 * @return The parameter's Type*, or NULL on out-of-range or any other type.
 * @details Convenience wrapper: TypeParamAt(ty, index).
 */
Type *__builtin_ast_type_param_at(Type *ty, int index);

/*! @brief Test whether a function or block type is variadic.
 * @param ty The type to inspect.
 * @return True for variadic function and block types, false otherwise.
 * @details Convenience wrapper: TypeIsVariadic(ty).
 */
bool __builtin_ast_type_is_variadic(Type *ty);

/*! @brief Return the user-visible name of a type, if any.
 * @param ty The type to inspect.
 * @return A freshly-allocated NUL-terminated string: the tag, else the typedef
 * name, else the spelling of a builtin scalar ("int", "unsigned long"). NULL
 * for any other type, such as a pointer, an array or an untagged aggregate
 * with no typedef.
 * @details Convenience wrapper: TypeName(ty).
 */
const char *__builtin_ast_type_name(Type *ty);

/*! @brief Return a valid C identifier fragment naming `ty`.
 * @param ty The type to inspect.
 * @return A short identifier-safe builtin spelling ("int", "double",
 *   "ulong", ...) for builtin scalar types, else TypeName(ty), or NULL.
 * @details Convenience wrapper: TypeCName(ty). Intended for naming
 *   generated functions, e.g. sum_<T> from GenerateSum(elem_type).
 */
const char *__builtin_ast_type_c_name(Type *ty);

/*! @brief Build a pointer-to-base type.
 * @param base The pointed-to type.
 * @return A Type* representing "base *", or NULL on error.
 * @details Convenience wrapper: MakePointer(base).
 */
Type *__builtin_ast_make_pointer(Type *base);

/*! @brief Build a fixed-length array type.
 * @param base The element type: a complete object type whose size is a multiple
 *        of its alignment.
 * @param length The element count.
 * @return A Type* representing "base[length]". Any other element type and an
 *         array over 2 GiB are errors.
 * @details Convenience wrapper: MakeArray(base, length).
 */
Type *__builtin_ast_make_array(Type *base, int length);

/*! @brief Build a pointer-to-function type, e.g. "T (*)(T)".
 * @param return_ty The function's return type.
 * @param param_types Array of parameter types (each copy_type()'d internally).
 * @param nparams Number of entries in param_types (max 16).
 * @return A Type* representing "return_ty (*)(param_types...)", or NULL on
 * error.
 * @details Convenience wrapper: MakeFuncPtrType(return_ty, param_types,
 * nparams).
 */
Type *__builtin_ast_make_func_ptr_type(Type *return_ty, Type **param_types,
                                       int nparams);

// qualified type constructors
/*! @brief Return a const-qualified copy of ty.
 * @param ty The type to qualify.
 * @return A const-qualified Type*, or NULL on error.
 * @details Convenience wrapper: MakeConst(ty).
 */
Type *__builtin_ast_make_const(Type *ty);
/*! @brief Return a copy of ty with an attribute, as if written on it.
 * @param ty The type to mark.
 * @param name The attribute's name, such as "noescape".
 * @return A marked Type*, or NULL on error.
 * @details The attribute's handler does not run. Convenience wrapper:
 *          MakeMarked(ty, name).
 */
Type *__builtin_ast_make_marked(Type *ty, const char *name);
/*! @brief Return a volatile-qualified copy of ty.
 * @param ty The type to qualify.
 * @return A volatile-qualified Type*, or NULL on error.
 * @details Convenience wrapper: MakeVolatile(ty).
 */
Type *__builtin_ast_make_volatile(Type *ty);

// Enum Reflection
/*! @brief Return the number of constants in an enum type.
 * @param enum_type The enum type to inspect.
 * @return The constant count, or -1 if enum_type is not an enum.
 * @details Convenience wrapper: EnumCount(ty).
 */
int __builtin_ast_enum_count(Type *enum_type);

/*! @brief Return the enum constant at a given index.
 * @param enum_type The enum type to inspect.
 * @param index Zero-based index.
 * @return The EnumConstant*, or NULL on out-of-range or non-enum.
 * @details Convenience wrapper: EnumAt(ty, index).
 */
EnumConstant *__builtin_ast_enum_at(Type *enum_type, int index);

/*! @brief Look up an enum constant by name.
 * @param enum_type The enum type to search.
 * @param name The constant name to look up.
 * @return The matching EnumConstant*, or NULL if not found.
 * @details Convenience wrapper: EnumFind(ty, name).
 */
EnumConstant *__builtin_ast_enum_find(Type *enum_type, const char *name);

/*! @brief Return the name of an enum constant.
 * @param ec The enum constant.
 * @return A NUL-terminated string owned by ec.
 * @details Convenience wrapper: EnumConstantName(ec).
 */
const char *__builtin_ast_enum_constant_name(EnumConstant *ec);

/*! @brief Return the integer value of an enum constant.
 * @param ec The enum constant.
 * @return The constant's integer value (int64_t to support C23 wide underlying
 * types).
 * @details Convenience wrapper: EnumConstantValue(ec).
 */
int64_t __builtin_ast_enum_constant_value(EnumConstant *ec);

/*! @brief Return the tag name of an enum type.
 * @param e The enum type to inspect.
 * @return A NUL-terminated string owned by e.
 * @details Convenience wrapper: EnumName(ty).
 */
const char *__builtin_ast_enum_name(Type *e);

/*! @brief Return the number of values in an enum type.
 * @param e The enum type to inspect.
 * @return The constant count, or -1 if e is not an enum.
 * @details Convenience wrapper: EnumValueCount(ty).
 */
int __builtin_ast_enum_value_count(Type *e);

/*! @brief Return the name of the enum constant at the given index.
 * @param e The enum type to inspect.
 * @param index Zero-based index.
 * @return A NUL-terminated string, or NULL on out-of-range.
 * @details Convenience wrapper: EnumValueName(ty, index).
 */
const char *__builtin_ast_enum_value_name(Type *e, int index);

/*! @brief Return the integer value of the enum constant at the given index.
 * @param e The enum type to inspect.
 * @param index Zero-based index.
 * @return The constant's integer value (int64_t), or -1 on out-of-range.
 * @details Convenience wrapper: EnumValue(ty, index).
 */
int64_t __builtin_ast_enum_value(Type *e, int index);

// Struct/Union Member Introspection
/*! @brief Return the number of members of a struct or union type.
 * @param struct_type The struct or union type to inspect.
 * @return The member count, or -1 if struct_type is not a struct/union.
 * @details Convenience wrapper: StructMemberCount(ty).
 */
int __builtin_ast_struct_member_count(Type *struct_type);

/*! @brief Return the member at the given index.
 * @param struct_type The struct or union type to inspect.
 * @param index Zero-based member index.
 * @return The Member*, or NULL on out-of-range or non-aggregate.
 * @details Convenience wrapper: StructMemberAt(ty, index).
 */
Member *__builtin_ast_struct_member_at(Type *struct_type, int index);

/*! @brief Look up a struct or union member by name.
 * @param struct_type The struct or union type to search.
 * @param name The member name to look up.
 * @return The matching Member*, or NULL if not found.
 * @details Convenience wrapper: StructMemberFind(ty, name).
 */
Member *__builtin_ast_struct_member_find(Type *struct_type, const char *name);

/*! @brief Return the name of a struct/union member.
 * @param m The member to inspect.
 * @return A NUL-terminated string owned by m.
 * @details Convenience wrapper: MemberName(m).
 */
const char *__builtin_ast_member_name(Member *m);

/*! @brief Return the type of a struct/union member.
 * @param m The member to inspect.
 * @return The member's Type*.
 * @details Convenience wrapper: MemberType(m).
 */
Type *__builtin_ast_member_type(Member *m);

/*! @brief Return the byte offset of a struct/union member.
 * @param m The member to inspect.
 * @return The offset in bytes.
 * @details Convenience wrapper: MemberOffset(m).
 */
int __builtin_ast_member_offset(Member *m);

/*! @brief Test whether a member is a bitfield.
 * @param m The member to inspect.
 * @return True if the member is a bitfield, false otherwise.
 * @details Convenience wrapper: MemberIsBitfield(m).
 */
bool __builtin_ast_member_is_bitfield(Member *m);

/*! @brief Return the bit width of a bitfield member.
 * @param m The member to inspect.
 * @return The bit width for bitfield members, 0 otherwise.
 * @details Convenience wrapper: MemberBitfieldWidth(m).
 */
int __builtin_ast_member_bitfield_width(Member *m);

/*! @brief Compute the byte offset of a (possibly nested) member chain.
 * @param ty The starting struct/union type.
 * @param names An array of member names to walk, innermost last.
 * @param n The number of names in the chain.
 * @return The summed byte offset, or -1 if any name cannot be resolved.
 * @details Convenience wrapper: OffsetofChain(ty, "a", "b", ...).
 */
int64_t __builtin_ast_offsetof_chain(Type *ty, const char **names, int n);

/*! @brief The function that is an operator for two operands of a struct or union.
 * @param ty The struct or union.
 * @param symbol The operator, as "==".
 * @return Its Obj*, or NULL. After NULL, defining the operator later in the
 *         file is an error, so generated code never disagrees with it.
 * @details Convenience wrapper: TypeOperator(ty, symbol).
 */
Obj *__builtin_ast_type_operator(Type *ty, const char *symbol);
/*! @brief The method of a struct or union with a name, static ones excluded.
 * @param ty The struct or union.
 * @param name The method's name.
 * @return Its Obj*, or NULL, with the same rule as TypeOperator().
 * @details Convenience wrapper: TypeMethod(ty, name).
 */
Obj *__builtin_ast_type_method(Type *ty, const char *name);
/*! @brief As TypeMethod(), but the method may still be defined after NULL.
 * @param ty The struct or union.
 * @param name The method's name.
 * @return Its Obj*, or NULL.
 * @details Convenience wrapper: TypeMethodSoFar(ty, name).
 */
Obj *__builtin_ast_type_method_so_far(Type *ty, const char *name);
/*! @brief The static method of a struct or union with a name.
 * @param ty The struct or union.
 * @param name The method's name.
 * @return Its Obj*, or NULL, with the same rule as TypeOperator().
 * @details Convenience wrapper: TypeStaticMethod(ty, name).
 */
Obj *__builtin_ast_type_static_method(Type *ty, const char *name);

// Global Symbol Introspection
/*! @brief Look up a global symbol by name.
 * @param name The global name to look up.
 * @return The matching Obj*, or NULL if not found.
 * @details Convenience wrapper: FindGlobal(name).
 */
Obj *__builtin_ast_find_global(const char *name);

/*! @brief Return the total number of global symbols.
 * @return The count of globals.
 * @details Convenience wrapper: GlobalCount().
 */
int __builtin_ast_global_count(void);

/*! @brief Return the global symbol at the given index.
 * @param index Zero-based global index.
 * @return The Obj* at the given slot, or NULL on out-of-range.
 * @details Convenience wrapper: GlobalAt(index).
 */
Obj *__builtin_ast_global_at(int index);

/*! @brief Return the name of a global object.
 * @param obj The object to inspect.
 * @return A NUL-terminated string owned by obj.
 * @details Convenience wrapper: ObjName(obj).
 */
const char *__builtin_ast_obj_name(Obj *obj);

/*! @brief Return the type of a global object.
 * @param obj The object to inspect.
 * @return The object's Type*.
 * @details Convenience wrapper: ObjType(obj).
 */
Type *__builtin_ast_obj_type(Obj *obj);

/*! @brief Test whether a global object is a function.
 * @param obj The object to inspect.
 * @return True for functions, false for variables.
 * @details Convenience wrapper: ObjIsFunction(obj).
 */
bool __builtin_ast_obj_is_function(Obj *obj);

/*! @brief Test whether a global object has a definition.
 * @param obj The object to inspect.
 * @return True for defined objects, false for declarations only.
 * @details Convenience wrapper: ObjIsDefinition(obj).
 */
bool __builtin_ast_obj_is_definition(Obj *obj);

/*! @brief Test whether a global object has internal (static) linkage.
 * @param obj The object to inspect.
 * @return True for static linkage, false for external.
 * @details Convenience wrapper: ObjIsStatic(obj).
 */
bool __builtin_ast_obj_is_static(Obj *obj);

/*! @brief The object a variable's initializer points at, at byte `offset`.
 * @param var A variable Obj.
 * @param offset Byte offset of a pointer within it.
 * @return The variable, function or string literal whose address the
 *         initializer stores there, or NULL when it stores none.
 * @details Convenience wrapper: VarInitTarget(var, offset).
 */
Obj *__builtin_ast_var_init_target(Obj *var, int64_t offset);

/*! @brief The offset in bytes into VarInitTarget(var, offset).
 * @param var A variable Obj.
 * @param offset Byte offset of a pointer within it.
 * @return The offset, 0 when the initializer stores no address there.
 * @details Convenience wrapper: VarInitAddend(var, offset).
 */
int64_t __builtin_ast_var_init_addend(Obj *var, int64_t offset);

/*! @brief Read an integer from a variable's initializer.
 * @param var A variable Obj.
 * @param offset Byte offset within it.
 * @param size 1, 2, 4 or 8 bytes.
 * @param out Receives the value, sign-extended.
 * @return false past the end of the variable, where it has no initializer or
 *         where an address is stored.
 * @details Convenience wrapper: VarInitInt(var, offset, size, &value).
 */
bool __builtin_ast_var_init_int(Obj *var, int64_t offset, int size,
                                int64_t *out);

/*! @brief The expressions a variable's initializer was written with.
 * @param var A variable Obj of static storage.
 * @param out Receives up to `capacity` nodes, in memory order. May be NULL when
 *        `capacity` is 0.
 * @param capacity How many nodes `out` has room for.
 * @return How many there are, which may be more than `capacity`. One that a
 *         range designator repeats is counted once.
 * @details Convenience wrapper: VarInitExprs(var, out, capacity).
 */
int __builtin_ast_var_init_exprs(Obj *var, void *out, int capacity);

/*! @brief Return the top-level block of a function definition.
 * @param fn A function Obj.
 * @return The body NK_BLOCK, or NULL for a declaration or a non-function.
 * @details Convenience wrapper: FnBody(fn).
 */
Node *__builtin_ast_function_body(Obj *fn);

/*! @brief Return the number of parameters of a function definition.
 * @param fn A function Obj.
 * @return The parameter count, 0 for a declaration.
 * @details Convenience wrapper: FnParamCount(fn).
 */
int __builtin_ast_function_param_count(Obj *fn);
/*! @brief The function a nested function or block is written in, or NULL.
 * @param fn Function, or NULL. */
Obj *__builtin_ast_function_parent(Obj *fn);

/*! @brief Whether a block or nested function reads or writes a local.
 * @param obj Variable, or NULL. */
bool __builtin_ast_obj_is_captured(Obj *obj);

/*! @brief Whether an object is a local variable or a parameter.
 * @param obj Variable, or NULL. A `static` local is not one. */
bool __builtin_ast_obj_is_local(Obj *obj);

/*! @brief The function `__attribute__((cleanup(f)))` names for a local.
 * @param obj Variable, or NULL.
 * @return The function, or NULL. */
Obj *__builtin_ast_obj_cleanup(Obj *obj);

/*! @brief Return a parameter of a function definition, in declaration order.
 * @param fn A function Obj.
 * @param index Zero-based parameter index.
 * @return The parameter Obj (name and type), or NULL when out of range.
 * @details Convenience wrapper: FnParamAt(fn, i).
 */
Obj *__builtin_ast_function_param_at(Obj *fn, int index);

/*! @brief Return the number of source-level locals of a function definition.
 * @param fn A function Obj.
 * @return The local count; parameters and compiler temporaries are excluded.
 * @details Convenience wrapper: FnLocalCount(fn).
 */
int __builtin_ast_function_local_count(Obj *fn);

/*! @brief Return a local variable of a function definition, in declaration
 * order.
 * @param fn A function Obj.
 * @param index Zero-based local index.
 * @return The local Obj, or NULL when out of range.
 * @details Convenience wrapper: FnLocalAt(fn, i).
 */
Obj *__builtin_ast_function_local_at(Obj *fn, int index);

/*! @brief Return the next Obj in the list that holds obj.
 * @param obj A parameter, local or global Obj.
 * @return The next Obj, or NULL at the end.
 * @details Convenience wrapper: ObjNext(obj).
 */
Obj *__builtin_ast_obj_next(Obj *obj);

/*! @def FindType
 * @brief Look up a type by tag or typedef name.
 * @param name A name, or "struct X"/"union X"/"enum X". */
#define FindType(name) __builtin_ast_find_type(name)

/*! @def TypeExists
 * @brief Check whether a type is currently in scope by name.
 * @param name The type name to look up. */
#define TypeExists(name) __builtin_ast_type_exists(name)

/*! @def GetType
 * @brief Look up a type by name, resolving any standard base-type spelling
 *        ("unsigned char", "long long", ...); an unresolved name is a hard
 *        comptime error. Use FindType/TypeExists to probe without erroring.
 * @param name The type name to look up. */
#define GetType(name) __builtin_ast_get_type(name)

// Type introspection — no VM needed
/*! @def TypeKind
 * @brief Return the TypeKind tag of a type.
 * @param ty The type to inspect. */
#define TypeKind(ty) __builtin_ast_type_kind(ty)

/*! @def TypeSize
 * @brief Return @c sizeof(ty) in bytes.
 * @param ty The type to inspect. */
#define TypeSize(ty) __builtin_ast_type_size(ty)

/*! @def TypeAlign
 * @brief Return @c _Alignof(ty) in bytes.
 * @param ty The type to inspect. */
#define TypeAlign(ty) __builtin_ast_type_align(ty)

/*! @def TypeIsUnsigned
 * @brief Test whether an integer type is unsigned.
 * @param ty The type to inspect. */
#define TypeIsUnsigned(ty) __builtin_ast_type_is_unsigned(ty)

/*! @def TypeUnqualified
 * @brief The type without const, volatile, restrict or _Atomic. */
#define TypeUnqualified(ty) __builtin_ast_type_unqualified(ty)
/*! @def TypeSame
 * @brief Test whether two types are the same, apart from their qualifiers.
 * @param a The first type.
 * @param b The second type. */
#define TypeSame(a, b) __builtin_ast_type_same(a, b)
/*! @def TypeIsConst
 * @brief Test whether a type is const-qualified.
 * @param ty The type to inspect. */
#define TypeIsConst(ty) __builtin_ast_type_is_const(ty)
/*! @def TypeIsVolatile
 * @brief Whether a type is volatile-qualified. */
#define TypeIsVolatile(ty) __builtin_ast_type_is_volatile(ty)
/*! @def TypeIsAtomic
 * @brief Whether a type is _Atomic. */
#define TypeIsAtomic(ty) __builtin_ast_type_is_atomic(ty)
/*! @def TypeIsVector
 * @brief Whether a type is a vector, whose kind is TK_ARRAY. */
#define TypeIsVector(ty) __builtin_ast_type_is_vector(ty)
/*! @def TypeBitWidth
 * @brief The width of an integer type, N for `_BitInt(N)`. */
#define TypeBitWidth(ty) __builtin_ast_type_bit_width(ty)
/*! @def ObjIsCaptured
 * @brief Whether a block or nested function reads or writes a local. */
#define ObjIsCaptured(obj) __builtin_ast_obj_is_captured(obj)
/*! @def ObjIsLocal
 * @brief Whether an object is a local variable or a parameter. */
#define ObjIsLocal(obj) __builtin_ast_obj_is_local(obj)
/*! @def ObjCleanup
 * @brief The function a local's cleanup attribute names, or NULL. */
#define ObjCleanup(obj) __builtin_ast_obj_cleanup(obj)

/*! @def TypeBase
 * @brief Return the element type of a pointer or array, or the type of the parts
 * of a complex number. Otherwise NULL.
 * @param ty The type to inspect. */
#define TypeBase(ty) __builtin_ast_type_base(ty)

/*! @def TypeArrayLen
 * @brief Return the fixed length of an array type.
 * @param ty The array type to inspect. */
#define TypeArrayLen(ty) __builtin_ast_type_array_len(ty)

/*! @def TypeVlaLen
 * @brief Return the length of a variable-length array type.
 * @param ty The array type to inspect. */
#define TypeVlaLen(ty) __builtin_ast_type_vla_len(ty)

/*! @def TypeReturnType
 * @brief Return the return type of a function or block type.
 * @param ty The function or block type to inspect. */
#define TypeReturnType(ty) __builtin_ast_type_return_type(ty)

/*! @def TypeParamCount
 * @brief Return the number of declared parameters of a function or block type.
 * @param ty The function or block type to inspect. */
#define TypeParamCount(ty) __builtin_ast_type_param_count(ty)

/*! @def TypeParamAt
 * @brief Return the type of the parameter at the given index.
 * @param ty The function or block type to inspect.
 * @param i Zero-based parameter index. */
#define TypeParamAt(ty, i) __builtin_ast_type_param_at(ty, i)

/*! @def TypeIsVariadic
 * @brief Test whether a function or block type is variadic.
 * @param ty The type to inspect. */
#define TypeIsVariadic(ty) __builtin_ast_type_is_variadic(ty)

/*! @def TypeName
 * @brief Return the user-visible name of a type, if any.
 * @param ty The type to inspect. */
#define TypeName(ty) __builtin_ast_type_name(ty)

/*! @def TypeCName
 * @brief Return a valid C identifier fragment naming @a ty (for naming
 * generated functions).
 * @param ty The type to inspect. */
#define TypeCName(ty) __builtin_ast_type_c_name(ty)

/*! @def MakePointer
 * @brief Build a pointer-to-base type.
 * @param base The pointed-to type. */
#define MakePointer(base) __builtin_ast_make_pointer(base)

/*! @def MakeArray
 * @brief Build a fixed-length array type.
 * @param base The element type.
 * @param len The element count. */
#define MakeArray(base, len) __builtin_ast_make_array(base, len)

/*! @def MakeFuncPtrType
 * @brief Build a pointer-to-function type, e.g. @c "T (*)(T)".
 * @param ret The function's return type.
 * @param params Array of parameter types.
 * @param n Number of entries in params (max 16). */
#define MakeFuncPtrType(ret, params, n)                                        \
    __builtin_ast_make_func_ptr_type(ret, params, n)

// qualified type constructors
/*! @def MakeConst
 * @brief Return a const-qualified copy of @a ty.
 * @param ty The type to qualify. */
#define MakeConst(ty) __builtin_ast_make_const(ty)

/*! @def MakeMarked
 * @brief Return a copy of @a ty with the attribute @a name, for a parameter of
 * a generated function: @c ParamHasAttr finds it. Its handler does not run.
 * @param ty The type to mark.
 * @param name The attribute's name, such as "noescape". */
#define MakeMarked(ty, name) __builtin_ast_make_marked(ty, name)

/*! @def MakeVolatile
 * @brief Return a volatile-qualified copy of @a ty.
 * @param ty The type to qualify. */
#define MakeVolatile(ty) __builtin_ast_make_volatile(ty)

/*! @def EnumCount
 * @brief Return the number of constants in an enum type.
 * @param ty The enum type to inspect. */
#define EnumCount(ty) __builtin_ast_enum_count(ty)

/*! @def EnumAt
 * @brief Return the enum constant at a given index.
 * @param ty The enum type to inspect.
 * @param i Zero-based index. */
#define EnumAt(ty, i) __builtin_ast_enum_at(ty, i)

/*! @def EnumFind
 * @brief Look up an enum constant by name.
 * @param ty The enum type to search.
 * @param name The constant name to look up. */
#define EnumFind(ty, name) __builtin_ast_enum_find(ty, name)

/*! @def EnumConstantName
 * @brief Return the name of an enum constant.
 * @param ec The enum constant. */
#define EnumConstantName(ec) __builtin_ast_enum_constant_name(ec)

/*! @def EnumConstantValue
 * @brief Return the integer value of an enum constant.
 * @param ec The enum constant. */
#define EnumConstantValue(ec) __builtin_ast_enum_constant_value(ec)

/*! @def EnumName
 * @brief Return the tag name of an enum type.
 * @param ty The enum type to inspect. */
#define EnumName(ty) __builtin_ast_enum_name(ty)

/*! @def EnumValueCount
 * @brief Return the number of values in an enum type.
 * @param ty The enum type to inspect. */
#define EnumValueCount(ty) __builtin_ast_enum_value_count(ty)

/*! @def EnumValueName
 * @brief Return the name of the enum constant at the given index.
 * @param ty The enum type to inspect.
 * @param i Zero-based index. */
#define EnumValueName(ty, i) __builtin_ast_enum_value_name(ty, i)

/*! @def EnumValue
 * @brief Return the integer value of the enum constant at the given index.
 * @param ty The enum type to inspect.
 * @param i Zero-based index. */
#define EnumValue(ty, i) __builtin_ast_enum_value(ty, i)

/*! @def StructMemberCount
 * @brief Return the number of members of a struct or union type.
 * @param ty The struct or union type to inspect. */
#define StructMemberCount(ty) __builtin_ast_struct_member_count(ty)

/*! @def StructMemberAt
 * @brief Return the member at the given index.
 * @param ty The struct or union type to inspect.
 * @param i Zero-based member index. */
#define StructMemberAt(ty, i) __builtin_ast_struct_member_at(ty, i)

/*! @def StructMemberFind
 * @brief Look up a struct or union member by name.
 * @param ty The struct or union type to search.
 * @param name The member name to look up. */
#define StructMemberFind(ty, name) __builtin_ast_struct_member_find(ty, name)

/*! @def MemberName
 * @brief Return the name of a struct/union member.
 * @param m The member to inspect. */
#define MemberName(m) __builtin_ast_member_name(m)

/*! @def MemberType
 * @brief Return the type of a struct/union member.
 * @param m The member to inspect. */
#define MemberType(m) __builtin_ast_member_type(m)

/*! @def MemberOffset
 * @brief Return the byte offset of a struct/union member.
 * @param m The member to inspect. */
#define MemberOffset(m) __builtin_ast_member_offset(m)

/*! @def MemberIsBitfield
 * @brief Test whether a member is a bitfield.
 * @param m The member to inspect. */
#define MemberIsBitfield(m) __builtin_ast_member_is_bitfield(m)

/*! @def MemberBitfieldWidth
 * @brief Return the bit width of a bitfield member.
 * @param m The member to inspect. */
#define MemberBitfieldWidth(m) __builtin_ast_member_bitfield_width(m)

// ForeachMember(type, varname, body) — host-side (comptime
// C) loop over the members of a struct/union type. `varname` is bound to
// each Member* in turn; `body` is a compound statement run once per
// member at macro-evaluation time (typically building AST nodes via
// BlockAddStmt etc.). Two-layer __COUNTER__ indirection gives each
// call-site unique loop-variable names so ForeachMember can be nested.
#define __builtin_foreach_member_body(type, varname, body, uid)                  \
    do {                                                                         \
        Type *__builtin_fem_ty_##uid = (type);                                   \
        int   __builtin_fem_n_##uid = StructMemberCount(__builtin_fem_ty_##uid); \
        for (int __builtin_fem_i_##uid = 0;                                      \
             __builtin_fem_i_##uid < __builtin_fem_n_##uid;                      \
             __builtin_fem_i_##uid++) {                                          \
            Member *varname =                                                    \
                StructMemberAt(__builtin_fem_ty_##uid, __builtin_fem_i_##uid);   \
            body                                                                 \
        }                                                                        \
    } while (0)

#define __builtin_foreach_member_uid(type, varname, body, uid)                 \
    __builtin_foreach_member_body(type, varname, body, uid)

/*! @def ForeachMember
 * @brief Host-side loop over the members of a struct/union type, evaluated at
 * macro-execution (compile) time.
 * @param type The struct/union Type* to iterate.
 * @param varname Identifier bound to each Member* in turn.
 * @param body Compound statement run once per member (typically builds AST
 * nodes via BlockAddStmt etc.).
 * @details Nestable: a two-layer __COUNTER__ indirection gives each call site
 * unique loop-variable names. */
#define ForeachMember(type, varname, body)                                     \
    __builtin_foreach_member_uid(type, varname, body, __COUNTER__)

/*! @def OffsetofChain
 * @brief Compute the byte offset of a (possibly nested) member chain as a
 * MakeIntLiteral AST node.
 * @param type The starting struct/union type.
 * @param ... Member names to walk, innermost last. */
#define OffsetofChain(type, ...)                                               \
    MakeIntLiteral(__builtin_ast_offsetof_chain(                               \
        type, (const char *[]){__VA_ARGS__},                                   \
        (int)(sizeof((const char *[]){__VA_ARGS__}) / sizeof(const char *))))

/*! @def TypeOperator
 * @brief The function that is an operator for two operands of a type.
 * @param ty The struct or union.
 * @param symbol The operator, as "==". */
#define TypeOperator(ty, symbol) __builtin_ast_type_operator(ty, symbol)
/*! @def TypeMethod
 * @brief The method of a type with a name.
 * @param ty The struct or union.
 * @param name The method's name. */
#define TypeMethod(ty, name) __builtin_ast_type_method(ty, name)
/*! @def TypeMethodSoFar
 * @brief As TypeMethod, but the method may still be defined after NULL.
 * @param ty The struct or union.
 * @param name The method's name. */
#define TypeMethodSoFar(ty, name) __builtin_ast_type_method_so_far(ty, name)
/*! @def TypeStaticMethod
 * @brief The static method of a type with a name.
 * @param ty The struct or union.
 * @param name The method's name. */
#define TypeStaticMethod(ty, name) __builtin_ast_type_static_method(ty, name)

/*! @def FindGlobal
 * @brief Look up a global symbol by name.
 * @param name The global name to look up. */
#define FindGlobal(name) __builtin_ast_find_global(name)

/*! @def VarInitTarget
 * @brief The object a variable's initializer points at, or NULL. */
#define VarInitTarget(var, offset) __builtin_ast_var_init_target(var, offset)

/*! @def VarInitAddend
 * @brief The offset in bytes into VarInitTarget(var, offset). */
#define VarInitAddend(var, offset) __builtin_ast_var_init_addend(var, offset)

/*! @def VarInitInt
 * @brief Read an integer from a variable's initializer. */
#define VarInitInt(var, offset, size, out)                                     \
    __builtin_ast_var_init_int(var, offset, size, out)

/*! @def VarInitExprs
 * @brief The expressions a variable's initializer was written with. */
#define VarInitExprs(var, out, capacity)                                       \
    __builtin_ast_var_init_exprs(var, out, capacity)

/*! @def GlobalCount
 * @brief Return the total number of global symbols. */
#define GlobalCount() __builtin_ast_global_count()

/*! @def GlobalAt
 * @brief Return the global symbol at the given index.
 * @param i Zero-based global index. */
#define GlobalAt(i) __builtin_ast_global_at(i)

/*! @def ObjName
 * @brief Return the name of a global object.
 * @param obj The object to inspect. */
#define ObjName(obj) __builtin_ast_obj_name(obj)

/*! @def ObjType
 * @brief Return the type of a global object.
 * @param obj The object to inspect. */
#define ObjType(obj) __builtin_ast_obj_type(obj)

/*! @def ObjIsFunction
 * @brief Test whether a global object is a function.
 * @param obj The object to inspect. */
#define ObjIsFunction(obj) __builtin_ast_obj_is_function(obj)

/*! @def ObjIsDefinition
 * @brief Test whether a global object has a definition.
 * @param obj The object to inspect. */
#define ObjIsDefinition(obj) __builtin_ast_obj_is_definition(obj)

/*! @def ObjIsStatic
 * @brief Test whether a global object has internal (static) linkage.
 * @param obj The object to inspect. */
#define ObjIsStatic(obj) __builtin_ast_obj_is_static(obj)

/*! @def FnBody
 * @brief Return the top-level block of a function definition.
 * @param fn A function Obj. */
#define FnBody(fn) __builtin_ast_function_body(fn)

/*! @def FnParamCount
 * @brief Return the number of parameters of a function definition.
 * @param fn A function Obj. */
#define FnParamCount(fn) __builtin_ast_function_param_count(fn)
/*! @def FnParent
 * @brief The function a nested function or block is written in, or NULL. */
#define FnParent(fn) __builtin_ast_function_parent(fn)

/*! @def FnParamAt
 * @brief Return a parameter of a function definition, in declaration order.
 * @param fn A function Obj.
 * @param i Zero-based parameter index. */
#define FnParamAt(fn, i) __builtin_ast_function_param_at(fn, i)

/*! @def FnLocalCount
 * @brief Return the number of source-level locals of a function definition.
 * @param fn A function Obj. */
#define FnLocalCount(fn) __builtin_ast_function_local_count(fn)

/*! @def FnLocalAt
 * @brief Return a local variable of a function definition, in declaration
 * order.
 * @param fn A function Obj.
 * @param i Zero-based local index. */
#define FnLocalAt(fn, i) __builtin_ast_function_local_at(fn, i)

/*! @def ObjNext
 * @brief Return the next Obj in the list that holds obj.
 * @param obj A parameter, local or global Obj. */
#define ObjNext(obj) __builtin_ast_obj_next(obj)

#ifdef __cplusplus
}
#endif
