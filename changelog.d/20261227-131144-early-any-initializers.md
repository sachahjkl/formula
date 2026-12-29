type: Fixed

**Early reads of `any` initializers**: A `#run` in a constant declaration or file assertion can read context defaults and global initializers of type `any` before the normal declaration checks.
