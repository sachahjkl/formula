typedef struct {} Empty;
typedef struct { float absent[0]; } Empty_Wrapper;

typedef struct { float first, second; float absent[0]; } Direct;
typedef struct { float first, second; float absent[2][0]; } Array_Dimensions;
typedef struct { Direct pair; } Nested;
typedef struct { float first, second; Empty empty; Empty_Wrapper wrapped[2]; } With_Empty_Records;
// One full NEON register contains four 32-bit lanes.
typedef unsigned int Vector __attribute__((vector_size(4 * sizeof(unsigned int))));
typedef struct { Vector first, second; float absent[0]; } Vector_Pair;

_Static_assert(sizeof(Empty) == 0 && sizeof(Empty_Wrapper) == 0, "Empty layout");
_Static_assert(sizeof(Direct) == 2 * sizeof(float) && _Alignof(Direct) == _Alignof(float), "Direct layout");
_Static_assert(sizeof(Array_Dimensions) == sizeof(Direct) && _Alignof(Array_Dimensions) == _Alignof(Direct), "Array_Dimensions layout");
_Static_assert(sizeof(Nested) == sizeof(Direct) && _Alignof(Nested) == _Alignof(Direct), "Nested layout");
_Static_assert(sizeof(With_Empty_Records) == sizeof(Direct) && _Alignof(With_Empty_Records) == _Alignof(Direct), "With_Empty_Records layout");
_Static_assert(sizeof(Vector_Pair) == 2 * sizeof(Vector) && _Alignof(Vector_Pair) == _Alignof(Vector), "Vector_Pair layout");

extern Direct formula_aggregate_direct(Direct value);
extern Array_Dimensions formula_aggregate_array_dimensions(Array_Dimensions value);
extern Nested formula_aggregate_nested(Nested value);
extern With_Empty_Records formula_aggregate_empty_records(With_Empty_Records value);
extern Vector_Pair formula_aggregate_vector_pair(Vector_Pair value);
extern int formula_aggregate_fields_calls(void);

Direct c_aggregate_direct(Direct value) {
    return (Direct){.first = value.second, .second = value.first};
}

Array_Dimensions c_aggregate_array_dimensions(Array_Dimensions value) {
    return (Array_Dimensions){.first = value.second, .second = value.first};
}

Nested c_aggregate_nested(Nested value) {
    return (Nested){.pair = {.first = value.pair.second, .second = value.pair.first}};
}

With_Empty_Records c_aggregate_empty_records(With_Empty_Records value) {
    return (With_Empty_Records){.first = value.second, .second = value.first};
}

Vector_Pair c_aggregate_vector_pair(Vector_Pair value) {
    return (Vector_Pair){.first = value.second, .second = value.first};
}

int main(void) {
    // Formula uses codes 1 through 5 when it calls C. Keep both directions distinct.
    enum { direct_failure = 6, array_failure, nested_failure, empty_failure, vector_failure };
    // Both values are exact in binary32. A swap must change both fields.
    const float first = 2.25f;
    const float second = -4.5f;
    Direct direct = formula_aggregate_direct((Direct){.first = first, .second = second});
    if (direct.first != second || direct.second != first) return direct_failure;
    Array_Dimensions dimensions = formula_aggregate_array_dimensions((Array_Dimensions){.first = first, .second = second});
    if (dimensions.first != second || dimensions.second != first) return array_failure;
    Nested nested = formula_aggregate_nested((Nested){.pair = {.first = first, .second = second}});
    if (nested.pair.first != second || nested.pair.second != first) return nested_failure;
    With_Empty_Records empty_records = formula_aggregate_empty_records((With_Empty_Records){.first = first, .second = second});
    if (empty_records.first != second || empty_records.second != first) return empty_failure;

    // Alternating odd and even values expose lane swaps and field swaps.
    const Vector first_vector = {1, 3, 5, 7};
    const Vector second_vector = {2, 4, 6, 8};
    Vector_Pair vectors = formula_aggregate_vector_pair((Vector_Pair){.first = first_vector, .second = second_vector});
    for (unsigned int lane = 0; lane < sizeof(Vector) / sizeof(unsigned int); ++lane) {
        if (vectors.first[lane] != second_vector[lane] || vectors.second[lane] != first_vector[lane]) return vector_failure;
    }
    return formula_aggregate_fields_calls();
}
