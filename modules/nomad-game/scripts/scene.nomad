open hub game
    ## A reference to an existing scene.
    ## References become unavailable when the scene is removed.
    open class Scene
        ## The ID assigned to this scene when it was created.
        present id = system.INVALID_ID

        ## The name of this scene.
        name = ""

        ## The number of vertical tiles in this scene's map. Zero before map dimensions are set.
        present tileMapHeight = 0

        ## The number of horizontal tiles in this scene's map. Zero before map dimensions are set.
        present tileMapWidth = 0

        ## The RGBA tint of this scene. Component edits update this scene directly.
        tint = new Color

        ## The z-index used to order this scene.
        z = 0

        private cameraFollowEntityId = system.INVALID_ID
        private cameraXValue = 0.0
        private cameraYValue = 0.0
        private onPostUpdateCallback = game.SceneCallback.empty
        private onUpdateCallback = game.SceneCallback.empty
        private tileHeight = 0
        private tileWidth = 0

        private init id:int
            this.id = id
        end

        ## The camera's x position. Writing it stops following an entity.
        prop cameraX
            return this.cameraXValue
        set
            this.cameraXValue = value
            this.cameraFollowEntityId = system.INVALID_ID
        end

        ## The camera's y position. Writing it stops following an entity.
        prop cameraY
            return this.cameraYValue
        set
            this.cameraYValue = value
            this.cameraFollowEntityId = system.INVALID_ID
        end

        ## The height of this scene's map in pixels.
        prop tileMapHeightInPixels this.tileMapHeight * this.tileHeight

        ## The width of this scene's map in pixels.
        prop tileMapWidthInPixels this.tileMapWidth * this.tileWidth

        ## Adds a looping animation for a consecutive range of tiles.
        ## ---
        ## - tileName: Name of the first tile in the animation.
        ## - count: Number of consecutive tiles to animate.
        ## - speed: Scene updates per displayed tile frame.
        foreign fun addAnimatedTile tileName:string count:int speed:int

        ## Makes the camera follow an entity in this scene on scene updates.
        ## If the entity is missing or removed, following stops without changing the camera position.
        ## ---
        ## - entityId: ID of the entity to follow.
        fun cameraFollow entityId:int
            # Preserve the signed 32-bit engine ID conversion.
            this.cameraFollowEntityId = entityId & 0xFFFFFFFF
            if this.cameraFollowEntityId > 0x7FFFFFFF
                this.cameraFollowEntityId = this.cameraFollowEntityId - 0x100000000
            end
        end

        ## Creates a new entity for this scene.
        ## ---
        ## - x: X position of the entity.
        ## - y: Y position of the entity.
        ## - layer: Layer of the entity.
        ## - initializer: Message invoked with the newly created entity as this.
        fun createEntity x:float y:float layer:int initializer:game.Entity.CreationCallback
            this.createEntityThen x y layer initializer game.Entity.CreationCallback.empty
        end

        ## Creates a new entity for this scene by initializer name.
        ## ---
        ## - functionName: Name of a void script function taking one game.Entity argument.
        ## - x: X position of the entity.
        ## - y: Y position of the entity.
        ## - layer: Layer of the entity.
        fun createEntityByName functionName:string x:float y:float layer:int
            this.createEntityByNameThen functionName x y layer game.Entity.CreationCallback.empty
        end

        ## Creates an entity and executes a callback after creation.
        ## ---
        ## - functionName: Name of a void script function taking one game.Entity argument.
        ## - x: X position of the entity.
        ## - y: Y position of the entity.
        ## - layer: Layer of the entity.
        ## - function: Message invoked afterward with the created entity as this. An empty value is ignored.
        foreign fun createEntityByNameThen functionName:string x:float y:float layer:int function:game.Entity.CreationCallback

        ## Creates an entity and executes a callback after creation.
        ## ---
        ## - x: X position of the entity.
        ## - y: Y position of the entity.
        ## - layer: Layer of the entity.
        ## - initializer: Message invoked with the newly created entity as this.
        ## - onCreated: Message invoked afterward on the same entity. An empty value is ignored.
        foreign fun createEntityThen x:float y:float layer:int initializer:game.Entity.CreationCallback onCreated:game.Entity.CreationCallback

        ## Creates a text entity for this scene by initializer name.
        ## ---
        ## - functionName: Name of a void script function taking one game.Entity argument.
        ## - x: X position of the entity.
        ## - y: Y position of the entity.
        ## - layer: Layer of the entity.
        ## - text: Text to display for the entity.
        fun createTextByNameEntity functionName:string x:float y:float layer:int text:string
            this.createTextEntityAndThen functionName x y layer text game.Entity.CreationCallback.empty
        end

        ## Creates a text entity for this scene.
        ## ---
        ## - x: X position of the entity.
        ## - y: Y position of the entity.
        ## - layer: Layer of the entity.
        ## - text: Text to display for the entity.
        ## - initializer: Message invoked with the newly created entity as this.
        foreign fun createTextEntity x:float y:float layer:int text:string initializer:game.Entity.CreationCallback

        ## Creates a text entity and executes a callback after creation.
        ## ---
        ## - functionName: Name of a void script function taking one game.Entity argument.
        ## - x: X position of the entity.
        ## - y: Y position of the entity.
        ## - layer: Layer of the entity.
        ## - text: Text to display for the entity.
        ## - function: Message invoked afterward with the created entity as this. An empty value is ignored.
        foreign fun createTextEntityAndThen functionName:string x:float y:float layer:int text:string function:game.Entity.CreationCallback

        ## Loads an input mapping for this scene.
        ## ---
        ## - mappingName: Name of the input mapping to load.
        foreign fun loadInputMapping mappingName:string

        ## Loads a map for this scene.
        ## ---
        ## - mapName: Name of the map to load, without the .tmj extension.
        ## - tileSetTexture: Name of the tile set texture, without the .png extension.
        foreign fun loadMap mapName:string tileSetTexture:string

        ## Replaces the callback run after this scene's entities, physics, camera updates, and layer ordering.
        ## It runs on Game's host VM in this scene's context, before the frame number increments.
        ## ---
        ## - callback: A parameterless void callback. An empty callback disables this notification.
        fun onPostUpdate callback:game.SceneCallback
            this.onPostUpdateCallback = callback
        end

        ## Replaces the callback run before this scene's entities update.
        ## It runs on Game's host VM in this scene's context, without a current entity.
        ## ---
        ## - callback: A parameterless void callback. An empty callback disables this notification.
        fun onUpdate callback:game.SceneCallback
            this.onUpdateCallback = callback
        end

        ## Pauses all entities in this scene.
        foreign fun pauseAll

        ## Queues removal of this scene.
        foreign fun removeSelf

        ## Finds matching entities in every layer of this scene.
        ## Candidates are snapshotted before predicates run, including the current entity if it matches.
        ## Predicates run synchronously without implicitly changing the current scene or entity context.
        ## An unavailable scene or unbound predicate raises a runtime error.
        ## ---
        ## - predicate: Tests each candidate entity.
        ##
        ## A snapshot array of matching entity references in entity insertion order.
        ## The references do not keep native entities or scenes alive.
        foreign fun select predicate:game.SelectPredicate return game.Entity[]

        ## Sets both camera coordinates and stops following an entity.
        ## ---
        ## - x: X position of the camera.
        ## - y: Y position of the camera.
        fun setCameraPosition x:float y:float
            this.cameraX = x
            this.cameraY = y
        end

        ## Unpauses all entities in this scene.
        foreign fun unpauseAll
    end
end
