-- The editor of the recording of the home page: `formulatool record_demo` starts
-- `nvim --clean -u` with this file, so nothing comes from the person who records.
-- Formula has no syntax file of its own; it is close to Odin, whose syntax ships with nvim.
vim.filetype.add({ extension = { fm = "odin" } })
-- The keys are typed as they would be by hand: no indent or comment leader is added.
vim.cmd("filetype plugin indent off")
vim.cmd("syntax on")

vim.opt.number = true
vim.opt.termguicolors = true
vim.opt.background = "dark"
vim.cmd.colorscheme("habamax")
-- The black of the player stays behind the text.
for _, group in ipairs({ "Normal", "NormalNC", "LineNr", "SignColumn", "EndOfBuffer" }) do
	vim.api.nvim_set_hl(0, group, vim.tbl_extend("force", vim.api.nvim_get_hl(0, { name = group }), { bg = "NONE" }))
end

vim.opt.tabstop = 4
vim.opt.shiftwidth = 4
vim.opt.autoindent = false
vim.opt.shortmess:append("I")
vim.opt.swapfile = false
-- Without synchronized output, tmux forwards what changed instead of the whole screen at each key: a small cast.
vim.opt.termsync = false
vim.opt.shadafile = "NONE"
