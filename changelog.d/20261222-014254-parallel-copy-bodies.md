type: Changed

**Check independent generic copies in parallel.** Perf can check a complete slice copy on a worker. If the element type changes, the compiler discards the prediction and checks the current call.
