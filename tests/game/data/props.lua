-- The props of the proving ground: decorative objects that maps place
-- and that have no effect on the game. Each names the sprite that the art
-- tool phantomArt renders from the model in the models folder, and the
-- radius in cells that the map editor uses to find it. A prop that should
-- block the way needs the cliff class painted under it in the editor.
props = {
    { name = "rock", sprite = "rock", radius = 1 },
    { name = "wreck", sprite = "wreck", radius = 0.8 },
}
