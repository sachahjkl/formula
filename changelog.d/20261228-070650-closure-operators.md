type: Fixed

**Check closure lifetimes across operator calls.** The checker now rejects local captures returned through implicit and explicit operators. It accepts a borrowed callback after an operator replaces a local capture.
