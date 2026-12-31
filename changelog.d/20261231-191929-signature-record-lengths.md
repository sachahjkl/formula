type: Fixed

**Static selections in signature lengths**: Array lengths use earlier signature parameters to select record arguments and record namespace constants, including inside nested `#if` and `#run` expressions. A local with the same name takes priority. A bare parameter name cannot read a global with the same name. A signature parameter also hides a field promoted by `using`.
