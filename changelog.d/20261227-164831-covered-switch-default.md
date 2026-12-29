type: Fixed

**Unreachable switch defaults**: When the other cases cover the subject, the compiler excludes the default from the return check unless a case falls through to it. A default that no case enters no longer contributes closure bindings at the end of its body.
