# modules/mouse_handler.py

class MouseHandler:
    def __init__(self, command_handler, config_json, logger):
        """
        :param command_handler: The CommandHandler instance (to request make/model from MCU)
        :param config_json: The ConfigJSON instance (to store or retrieve known mice)
        :param logger: Your logger
        """
        self.command_handler = command_handler
        self.config_json = config_json
        self.logger = logger

    def initialize_mouse_info(self):
        """
        Asks the MCU for make/model info right away.
        This will trigger the CommandHandler to parse and store.
        """
        self.command_handler.request_device_make()
        self.command_handler.request_device_model()

    def add_new_mouse(self, make, model):
        """
        Manually adds a new mouse make & model to config.json
        """
        self.config_json.add_mouse_make(make, [model])
        self.logger.terminal_print(f"Added new mouse: Make='{make}', Model='{model}'")

    def get_all_makes_and_models(self):
        """
        Returns a dict of {Make: [Model, Model2, ...]}
        """
        mice_info = {}
        all_makes = self.config_json.get_makes()
        for make in all_makes:
            models = self.config_json.get_models(make)
            mice_info[make] = models
        return mice_info
