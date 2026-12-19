// EXPECT_COMPILE_ERROR
// C23: a _Decimal value whose *own* type is decimal cannot appear directly
// in an integer constant expression (array bound, case label, bit-field
// width, _Static_assert, enumerator) -- must produce a clean diagnostic,
// never a silent 0. Decimals are lowered as written, never folded.

int arr[1.5dd];

int main(void) {
    return sizeof(arr);
}
