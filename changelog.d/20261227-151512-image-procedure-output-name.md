type: Changed

**One output name per image procedure**: Set `image.Procedure.name` to the resolved output name when constructing an image. ELF, COFF, DWARF and CodeView use that field. Use `exported` to request a global symbol. Use `object_entry` to identify the procedure that startup calls. Formula declarations still accept `@(link_name)`.
